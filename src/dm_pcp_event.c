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

#include "pcp.h"
#include "dm_pcp.h"
#include <amxd/amxd_transaction.h>
#include <amxm/amxm.h>
#include <netmodel/common_api.h>

#define ME "pcp"

#define PCP_SERVER_PORT 5351
#define NO_LONGER_ENABLED true
#define DHCPV6_OPTION_AFTR 64

const char* pcpstatus_to_str(enum pcp_status pcpstatus) {
    const char* status = NULL;

    switch(pcpstatus) {
    case PCP_SUCCESS:
        status = "Enabled";
        break;
    case PCP_DISABLED:
        status = "Disabled";
        break;
    default:
        status = "Error";
    }

    return status;
}

static void set_status(amxd_object_t* obj, enum pcp_status status) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_object(&trans, obj);
    amxd_trans_set_value(cstring_t, &trans, "Status", pcpstatus_to_str(status));
    amxd_trans_apply(&trans, get_dm());
    amxd_trans_clean(&trans);
}

static int append_filter(UNUSED amxd_object_t* templ, amxd_object_t* instance, void* priv) {
    amxc_var_t* var = (amxc_var_t*) priv;
    amxc_var_t* subvar = NULL;
    char* ipaddress = amxd_object_get_value(cstring_t, instance, "RemoteHostIPAddress", NULL);
    uint32_t prefix = amxd_object_get_value(uint32_t, instance, "PrefixLength", NULL);
    uint32_t port = amxd_object_get_value(uint32_t, instance, "RemotePort", NULL);
    // todo RemotePortEndRange

    subvar = amxc_var_add(amxc_htable_t, var, NULL);
    amxc_var_add_key(cstring_t, subvar, "ipaddress", ipaddress);
    amxc_var_add_key(uint32_t, subvar, "port", port);
    amxc_var_add_key(int32_t, subvar, "prefix", prefix);

    FREE(ipaddress);
    return 0;
}

static int append_map(UNUSED amxd_object_t* templ, amxd_object_t* instance, void* priv) {
    amxc_var_t* var = (amxc_var_t*) priv;
    amxc_var_t* subvar = NULL;
    amxc_var_t* subsubvar = NULL;
    uint32_t lifetime = amxd_object_get_value(uint32_t, instance, "Lifetime", NULL);
    uint32_t port = amxd_object_get_value(uint32_t, instance, "InternalPort", NULL);
    int32_t protocol = amxd_object_get_value(int32_t, instance, "ProtocolNumber", NULL);
    // todo SuggestedExternalIPAddress, SuggestedExternalPort(Range), ThirdPartyAddress

    subvar = amxc_var_add(amxc_htable_t, var, NULL);
    amxc_var_add_key(cstring_t, subvar, "id", name(instance));
    amxc_var_add_key(uint32_t, subvar, "lifetime", lifetime);
    amxc_var_add_key(uint32_t, subvar, "port", port);
    amxc_var_add_key(int32_t, subvar, "protocol", protocol);

    subsubvar = amxc_var_add_key(amxc_llist_t, subvar, "filter", NULL);
    amxd_object_for_all(instance, "Filter.*", append_filter, subsubvar);
    return 0;
}

static int enable_server(UNUSED amxd_object_t* templ, amxd_object_t* instance, UNUSED void* priv) {
    amxd_object_t* client_obj = amxd_object_findf(instance, ".^.^");
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* var = NULL;
    uint32_t version = amxd_object_get_value(uint32_t, amxd_dm_findf(get_dm(), "PCP."), "PreferredVersion", NULL);
    char* address = amxd_object_get_value(cstring_t, instance, "ServerNameOrAddress", NULL);
    int rv = -1;

    SAH_TRACEZ_NOTICE(ME, "Enable server[%s]", name(instance));

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_str_empty_trace(address, exit, INFO, "Server[%s] is waiting for ServerNameOrAddress", name(instance));

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    var = amxc_var_add_key(amxc_htable_t, &args, "server", NULL);
    amxc_var_add_key(cstring_t, var, "id", name(instance));
    amxc_var_add_key(cstring_t, var, "client-id", name(client_obj));
    amxc_var_add_key(uint32_t, var, "version", version);
    amxc_var_add_key(cstring_t, var, "ipaddress", address);
    amxc_var_add_key(uint32_t, var, "port", PCP_SERVER_PORT);

    var = amxc_var_add_key(amxc_llist_t, &args, "map", NULL);
    amxd_object_for_all(instance, "InboundMapping.[Enable==true]", append_map, var);

    rv = amxm_execute_function("pcp", "pcp", "server-add", &args, &ret);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to execute mod[pcp] func[server-add]");
    }

    set_status(instance, PCP_SUCCESS);

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    free(address);

    return 0;
}

struct tss_priv {
    amxd_trans_t* trans;
    const char* status;
};

static int trans_set_status(UNUSED amxd_object_t* templ, amxd_object_t* instance, void* priv) {
    struct tss_priv* data = (struct tss_priv*) priv;
    amxd_trans_select_object(data->trans, instance);
    amxd_trans_set_value(cstring_t, data->trans, "Status", data->status);
    return 0;
}

int disable_server(UNUSED amxd_object_t* templ, amxd_object_t* instance, UNUSED void* priv) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* var = NULL;
    amxd_trans_t trans;
    struct tss_priv data = {&trans, "Disabled"};
    int rv = -1;

    SAH_TRACEZ_NOTICE(ME, "Disable server[%s]", name(instance));

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    var = amxc_var_add_key(amxc_htable_t, &args, "server", NULL);
    amxc_var_add_key(cstring_t, var, "id", name(instance));

    rv = amxm_execute_function("pcp", "pcp", "server-remove", &args, &ret);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to execute mod[pcp] func[server-remove]");
    }

    trans_set_status(NULL, instance, &data);
    amxd_object_for_all(instance, "InboundMapping.[Enable==true].", trans_set_status, &data);
    amxd_trans_apply(&trans, get_dm());

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxd_trans_clean(&trans);

    return 0;
}

struct tsa_priv {
    amxd_trans_t* trans;
    const char* name;
};

static int trans_set_address(UNUSED amxd_object_t* templ, amxd_object_t* instance, void* priv) {
    struct tsa_priv* data = (struct tsa_priv*) priv;
    amxd_trans_select_object(data->trans, instance);
    amxd_trans_set_value(cstring_t, data->trans, "ServerNameOrAddress", data->name);
    return 0;
}

static void dhcpv6_option_aftr_query_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    client_t* cfg = (client_t*) priv;
    const char* aftr_name = GET_CHAR(result, NULL);
    int rv = amxd_status_unknown_error;
    amxd_trans_t trans;
    struct tsa_priv data = {&trans, ""};

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    when_null_trace(cfg, exit, ERROR, "Userdata is empty");

    SAH_TRACEZ_INFO(ME, "DHCPv6 option AFTR_NAME changed from[%s] to[%s]", cfg->dhcpv6_option_aftr, aftr_name);

    if(string_empty(aftr_name)) {
        amxd_object_for_all(cfg->client_object, "Server.[Origin=='DHCPv6'].", trans_set_address, &data);
        rv = amxd_trans_apply(&trans, get_dm());
        if(rv != amxd_status_ok) {
            SAH_TRACEZ_WARNING(ME, "Transaction failed");
        }

        FREE(cfg->dhcpv6_option_aftr);
        amxd_object_for_all(cfg->client_object, "Server.[Enable==true && Origin=='DHCPv6'].", disable_server, cfg);
    } else {
        // todo what if not changed?
        free(cfg->dhcpv6_option_aftr);
        cfg->dhcpv6_option_aftr = strdup(aftr_name);

        data.name = aftr_name;
        amxd_object_for_all(cfg->client_object, "Server.[Origin=='DHCPv6'].", trans_set_address, &data);
        rv = amxd_trans_apply(&trans, get_dm());
        if(rv != amxd_status_ok) {
            SAH_TRACEZ_WARNING(ME, "Transaction failed");
        }

        // todo what if servers already enabled?
        amxd_object_for_all(cfg->client_object, "Server.[Enable==true && Origin=='DHCPv6'].", enable_server, cfg);
    }

exit:
    amxd_trans_clean(&trans);
}

static inline netmodel_query_t* open_query(client_t* cfg) {
    return netmodel_openQuery_getDHCPOption(cfg->netmodel_interface, "PCP", "req6", DHCPV6_OPTION_AFTR, netmodel_traverse_down, dhcpv6_option_aftr_query_cb, cfg);
}

static void enable_all(client_t* cfg) {
    SAH_TRACEZ_INFO(ME, "Enable server entries");

    if(cfg->dhcpv6_query == NULL) {
        cfg->dhcpv6_query = open_query(cfg);
        if(cfg->dhcpv6_query == NULL) {
            SAH_TRACEZ_ERROR(ME, "Failed to open dhcpv6 option query");
        }
    }

    amxd_object_for_all(cfg->client_object, "Server.[Enable==true && Origin=='Static'].", enable_server, cfg);

    set_status(cfg->client_object, PCP_SUCCESS);
}

static void disable_all(client_t* cfg) {
    SAH_TRACEZ_INFO(ME, "Disable server entries");

    amxd_object_for_all(cfg->client_object, "Server.[Enable==true].", disable_server, cfg);
}

static void handle_is_up(UNUSED const char* sig_name,
                         const amxc_var_t* data,
                         void* priv) {
    client_t* cfg = (client_t*) priv;
    bool isup = GET_BOOL(data, NULL);

    when_null_trace(cfg, exit, ERROR, "Userdata is empty");

    if(cfg->status == PCP_SUCCESS) {
        if(!isup) {
            SAH_TRACEZ_WARNING(ME, "PCP will be disable due to Interface changes");
            cfg->status = PCP_DISABLED;
        } else {
            SAH_TRACEZ_NOTICE(ME, "PCP already enabled.");
        }
    } else {
        if(isup) {
            SAH_TRACEZ_WARNING(ME, "PCP will be enabled");
            cfg->status = PCP_SUCCESS;
            if(cfg->enable) {
                enable_all(cfg);
            } else {
                SAH_TRACEZ_WARNING(ME, "PCP is configured but not enabled.");
            }
        }
    }
exit:
    return;
}

static bool activate_client(client_t* pcp_cfg) {
    SAH_TRACEZ_WARNING(ME, "Activate PCP client");

    SAH_TRACEZ_INFO(ME, "Create Netmodel isUp query for [%s]", pcp_cfg->name);

    pcp_cfg->isup_query = netmodel_openQuery_isUp(pcp_cfg->name, "PCP", "", netmodel_traverse_down, handle_is_up, (void*) pcp_cfg);
    when_null_trace(pcp_cfg->isup_query, exit, ERROR, "Failed to open isUp query");

exit:
    return true;
}

void deactivate_client(client_t* pcp_cfg) {
    int rv = amxd_status_unknown_error;
    amxd_trans_t trans;
    struct tsa_priv data = {&trans, ""};

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    pcp_cfg->status = PCP_DISABLED;

    CLOSE_QUERY(pcp_cfg->query);
    CLOSE_QUERY(pcp_cfg->isup_query);
    CLOSE_QUERY(pcp_cfg->dhcpv6_query);

    amxd_object_for_all(pcp_cfg->client_object, "Server.[Origin=='DHCPv6'].", trans_set_address, &data);
    rv = amxd_trans_apply(&trans, get_dm());
    if(rv != amxd_status_ok) {
        SAH_TRACEZ_WARNING(ME, "Transaction failed");
    }

    FREE(pcp_cfg->netmodel_interface);
    FREE(pcp_cfg->interface);
    FREE(pcp_cfg->name);
    FREE(pcp_cfg->dhcpv6_option_aftr);

    amxd_trans_clean(&trans);
}

static void handle_interface_ref(UNUSED const char* sig_name,
                                 const amxc_var_t* data,
                                 void* priv) {
    client_t* cfg = (client_t*) priv;
    const char* iface = GET_CHAR(data, NULL);

    when_null_trace(cfg, exit, ERROR, "Userdata is empty");

    if(string_empty(iface)) {
        SAH_TRACEZ_NOTICE(ME, "Iface is empty, stop PCP.");
        deactivate_client(cfg);
        set_status(cfg->client_object, PCP_DISABLED);
        goto exit;
    }

    if((cfg->interface == NULL) || (strcmp(iface, cfg->interface) != 0)) {
        FREE(cfg->interface);
        cfg->interface = strdup(iface);
        SAH_TRACEZ_NOTICE(ME, "New interface[%s], start PCP.", iface);
        activate_client(cfg);
    } else {
        SAH_TRACEZ_INFO(ME, "Interface[%s] not changed, do nothing.", iface);
    }
exit:
    return;
}

static bool get_ip_address_info(client_t* pcp_cfg, const char* name) {
    if(string_empty(name)) {
        SAH_TRACEZ_NOTICE(ME, "Interface name is NULL");
        FREE(pcp_cfg->interface);
        FREE(pcp_cfg->name);
        CLOSE_QUERY(pcp_cfg->query);
        return true;
    }

    if((pcp_cfg->name != NULL) && (strcmp(name, pcp_cfg->name) == 0)) {
        SAH_TRACEZ_INFO(ME, "Interface[%s] is unchanged", name);
        return true;
    }

    pcp_cfg->name = strdup(name);
    FREE(pcp_cfg->interface);

    if(pcp_cfg->query != NULL) {
        CLOSE_QUERY(pcp_cfg->query);
        SAH_TRACEZ_NOTICE(ME, "Close existing Netmodel query");
    }

    pcp_cfg->query = netmodel_openQuery_getFirstParameter(name, "PCP", "NetDevName", "netdev-bound", netmodel_traverse_down, handle_interface_ref, (void*) pcp_cfg);
    when_null_trace(pcp_cfg->query, exit, ERROR, "Failed to open NetDevName query");

exit:
    return true;
}

static int new_client(UNUSED amxd_object_t* templ, amxd_object_t* obj, UNUSED void* priv) {
    bool enable = amxd_object_get_value(bool, obj, "Enable", NULL);
    client_t* pcp_cfg = NULL;

    pcp_cfg = calloc(1, sizeof(client_t));
    pcp_cfg->client_object = obj;
    obj->priv = pcp_cfg;

    if(!enable) {
        SAH_TRACEZ_NOTICE(ME, "Deactivate PCP client");
        deactivate_client(pcp_cfg);
        set_status(pcp_cfg->client_object, PCP_DISABLED);
        pcp_cfg->enable = enable;
    } else {
        char* name = amxd_object_get_value(cstring_t, obj, "WANInterface", NULL);
        pcp_cfg->enable = enable;
        SAH_TRACEZ_NOTICE(ME, "PCP Enabled");

        if(name != NULL) {
            pcp_cfg->netmodel_interface = name;
            name = NULL;
            get_ip_address_info(pcp_cfg, pcp_cfg->netmodel_interface);
        }
        FREE(name);
    }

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
    char* name = NULL;
    client_t* pcp_cfg = (client_t*) obj->priv;

    if(!enable) {
        disable_all(pcp_cfg);
        SAH_TRACEZ_NOTICE(ME, "Deactivate PCP client");
        deactivate_client(pcp_cfg);
        set_status(pcp_cfg->client_object, PCP_DISABLED);
        pcp_cfg->enable = enable;
        return;
    }

    pcp_cfg->enable = enable;
    SAH_TRACEZ_NOTICE(ME, "PCP Enabled");

    name = amxd_object_get_value(cstring_t, obj, "WANInterface", NULL);
    if(name != NULL) {
        if(string_empty(pcp_cfg->netmodel_interface) || (strcmp(name, pcp_cfg->netmodel_interface) != 0)) {
            /* only execute this if the name is changing */
            FREE(pcp_cfg->netmodel_interface);
            pcp_cfg->netmodel_interface = strdup(name);
            get_ip_address_info(pcp_cfg, name);
        }
    } else {
        FREE(pcp_cfg->netmodel_interface);
    }
    FREE(name);
}

void _server_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* server_obj = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));
    amxd_object_t* client_obj = NULL;
    client_t* pcp_cfg = NULL;
    bool enable = amxd_object_get_value(bool, server_obj, "Enable", NULL);

    when_false(enable, exit);

    client_obj = amxd_object_findf(templ, ".^");
    pcp_cfg = (client_t*) client_obj->priv;

    if(pcp_cfg->enable && (pcp_cfg->status == PCP_SUCCESS)) {
        const char* origin = GETP_CHAR(data, "parameters.Origin");
        if((strcmp(origin, "DHCPv6") == 0) && !string_empty(pcp_cfg->dhcpv6_option_aftr)) {
            int rv = amxd_status_unknown_error;
            amxd_trans_t trans;
            struct tsa_priv tsadata = {&trans, pcp_cfg->dhcpv6_option_aftr};

            amxd_trans_init(&trans);
            amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
            trans_set_address(NULL, server_obj, &tsadata);
            rv = amxd_trans_apply(&trans, get_dm());
            if(rv != amxd_status_ok) {
                SAH_TRACEZ_WARNING(ME, "Transaction failed");
            }
            amxd_trans_clean(&trans);
        }
        enable_server(NULL, server_obj, pcp_cfg);
    }

exit:
    return;
}

void _server_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* server_obj = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* client_obj = amxd_object_findf(server_obj, ".^.^");
    client_t* pcp_cfg = (client_t*) client_obj->priv;
    bool is_enabling = false;

    when_false(pcp_cfg->enable && (pcp_cfg->status == PCP_SUCCESS), exit);

    is_enabling = GETP_BOOL(data, "parameters.Enable.to");

    if(is_enabling) {
        enable_server(NULL, server_obj, pcp_cfg);
    } else {
        disable_server(NULL, server_obj, pcp_cfg);
    }

exit:
    return;
}

void add_inboundmaping(amxd_object_t* obj) {
    amxd_object_t* server_obj = amxd_object_findf(obj, ".^.^");
    amxd_object_t* client_obj = amxd_object_findf(server_obj, ".^.^");
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* var = NULL;
    client_t* pcp_cfg = (client_t*) client_obj->priv;
    bool enable = pcp_cfg->enable &&
        (pcp_cfg->status == PCP_SUCCESS) &&
        amxd_object_get_value(bool, obj, "Enable", NULL);
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    // todo enable changed -> call map-remove
    when_false_trace(enable, exit, NOTICE, "PCP is not enable, or no success status, or client is not enable");

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    var = amxc_var_add_key(amxc_htable_t, &args, "server", NULL);
    amxc_var_add_key(cstring_t, var, "id", name(server_obj));
    var = amxc_var_add_key(amxc_llist_t, &args, "map", NULL);
    append_map(NULL, obj, var);

    rv = amxm_execute_function("pcp", "pcp", "map-add", &args, &ret);
    when_false_trace(rv == 0, exit, ERROR, "Failed to add inbound mapping");

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return;
}

void remove_inboundmaping(amxd_object_t* obj, bool enable) {
    amxd_object_t* server_obj = amxd_object_findf(obj, ".^.^");
    amxd_object_t* client_obj = amxd_object_findf(server_obj, ".^.^");
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    client_t* pcp_cfg = (client_t*) client_obj->priv;
    enable &= pcp_cfg->enable &&
        (pcp_cfg->status == PCP_SUCCESS);
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_false_trace(enable, exit, NOTICE, "map not enabled");

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    var = amxc_var_add_key(amxc_htable_t, &args, "server", NULL);
    amxc_var_add_key(cstring_t, var, "id", name(server_obj));
    var = amxc_var_add_key(amxc_llist_t, &args, "map", NULL);
    subvar = amxc_var_add(amxc_htable_t, var, NULL);
    amxc_var_add_key(cstring_t, subvar, "id", name(obj));

    rv = amxm_execute_function("pcp", "pcp", "map-remove", &args, &ret);
    when_false_trace(rv == 0, exit, ERROR, "Failed to remove inbound mapping");

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

void _inboundmapping_added(UNUSED const char* const sig_name,
                           const amxc_var_t* const data,
                           UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* obj = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));

    add_inboundmaping(obj);
}

void _inboundmapping_changed(UNUSED const char* const sig_name,
                             const amxc_var_t* const data,
                             UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* enable_var = GETP_ARG(data, "parameters.Enable.to");
    bool is_disabling = (enable_var != NULL) && !GET_BOOL(enable_var, NULL);

    if(is_disabling) {
        remove_inboundmaping(obj, NO_LONGER_ENABLED);
    } else {
        add_inboundmaping(obj);
    }
}

void _filter_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* map_obj = amxd_object_findf(templ, ".^");

    add_inboundmaping(map_obj);
}

void _filter_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* filter_obj = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* map_obj = amxd_object_findf(filter_obj, ".^.^");

    add_inboundmaping(map_obj);
}

void _app_start(UNUSED const char* const sig_name,
                UNUSED const amxc_var_t* const data,
                UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_findf(get_dm(), "PCP.Client");

    amxd_object_for_all(obj, "*", new_client, NULL);
}

void _debug_changed(UNUSED const char* const sig_name,
                    const amxc_var_t* const data,
                    UNUSED void* const priv) {
    amxc_var_t args;
    amxc_var_t ret;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set(bool, &args, GETP_BOOL(data, "parameters.Debug.to"));

    rv = amxm_execute_function("pcp", "pcp", "debug", &args, &ret);
    when_false_trace(rv == 0, exit, ERROR, "Failed to toggle debug");

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

// Debugging - print events - activate in odl
void _print_event(const char* const sig_name,
                  const amxc_var_t* const data,
                  UNUSED void* const priv) {
    printf("event received - %s\n", sig_name);
    if(data != NULL) {
        printf("Event data = \n");
        fflush(stdout);
        amxc_var_dump(data, STDOUT_FILENO);
    }
}