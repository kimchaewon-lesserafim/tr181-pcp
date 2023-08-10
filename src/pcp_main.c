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

#include <string.h>
#include <stdlib.h>
#include <ares.h>

#include "pcp.h"
#include "dm_pcp.h"
#include <amxd/amxd_transaction.h>
#include <amxm/amxm.h>
#include <netmodel/client.h>

#define ME "pcp"

static amxd_dm_t* pcp_dm = NULL;
static amxo_parser_t* pcp_parser = NULL;
static amxc_var_t read_handlers;

amxd_dm_t* get_dm(void) {
    return pcp_dm;
}

amxo_parser_t* get_parser(void) {
    return pcp_parser;
}

static inline amxc_var_t* get_config(void) {
    return pcp_parser != NULL ? &pcp_parser->config : NULL;
}

const char* vendor_prefix(void) {
    const char* prefix = GET_CHAR(get_config(), "prefix_");
    return prefix == NULL ? "" : prefix;
}

static void read_handler(int fd, void* data) {
    amxc_var_t* var = (amxc_var_t*) data;
    amxc_var_t ret;
    int rv = -1;

    amxc_var_init(&ret);

    SAH_TRACEZ_INFO(ME, "Execute mod-pcp' read-handler");
    rv = amxm_execute_function("pcp", "pcp", "read-handler", var, &ret);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to execute mod-pcp' read-handler");
        amxo_connection_remove(get_parser(), fd); // otherwise stuck in read_handler loop
        amxc_var_delete(&var);
        goto exit;
    }

exit:
    amxc_var_clean(&ret);
}

static int event_loop_add_fd(UNUSED const char* function_name,
                             amxc_var_t* args,
                             UNUSED amxc_var_t* ret) {
    amxc_var_t* var = NULL;
    const char* key = GET_CHAR(args, "id");
    int fd = amxc_var_constcast(fd_t, GET_ARG(args, "fd"));

    if(string_empty(key)) {
        SAH_TRACEZ_WARNING(ME, "Cannot add fd to event loop without 'id'");
        return -1;
    }

    var = amxc_var_get_key(&read_handlers, key, AMXC_VAR_FLAG_DEFAULT);
    if(NULL != var) {
        int fd_old = amxc_var_constcast(fd_t, GET_ARG(var, "fd"));
        SAH_TRACEZ_INFO(ME, "Remove fd[%s] from event loop", GET_CHAR(var, "id"));
        amxo_connection_remove(get_parser(), fd_old);
    }

    if(fd > 0) {
        if(NULL == var) {
            var = amxc_var_add_new_key(&read_handlers, key);
        }
        amxc_var_move(var, args);

        SAH_TRACEZ_INFO(ME, "Add fd[%s] to event loop", key);

        amxo_connection_add(get_parser(), fd, read_handler, NULL, AMXO_CUSTOM, var);
    }

    return 0;
}

static enum pcp_status to_pcpstatus(const char* txt) {
    enum pcp_status pcpstatus = PCP_ERROR;

    when_str_empty(txt, exit);

    if(strcmp(txt, "Enabled") == 0) {
        pcpstatus = PCP_SUCCESS;
    }

exit:
    return pcpstatus;
}

static int inboundmapping_state_changed(UNUSED const char* function_name,
                                        amxc_var_t* args,
                                        UNUSED amxc_var_t* ret) {
    const char* cid = GET_CHAR(args, "client-id");
    const char* sid = GET_CHAR(args, "server-id");
    const char* mid = GET_CHAR(args, "map-id");
    const char* external_ip = GET_CHAR(args, "external-ip");
    uint32_t external_port = GET_UINT32(args, "external-port");
    amxd_object_t* obj = NULL;
    enum pcp_status status = to_pcpstatus(GET_CHAR(args, "status"));
    amxd_trans_t trans;
    amxd_status_t rv = amxd_status_unknown_error;

    amxd_trans_init(&trans);

    when_str_empty_trace(cid, exit, ERROR, "Missing client id");
    when_str_empty_trace(sid, exit, ERROR, "Missing server id");
    when_str_empty_trace(mid, exit, ERROR, "Missing map id");

    obj = amxd_dm_findf(get_dm(), "PCP.Client.[Alias=='%s'].Server.[Alias=='%s'].InboundMapping.[Alias=='%s']", cid, sid, mid);

    when_null_trace(obj, exit, ERROR, "Object[PCP.Client.%s.Server.%s.InboundMapping.%s.] not found", cid, sid, mid);
    when_null_trace(obj->priv, exit, ERROR, "Object[PCP.Client.%s.Server.%s.InboundMapping.%s.] has no private data", cid, sid, mid);

    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_object(&trans, obj);
    amxd_trans_set_value(cstring_t, &trans, "Status", pcpstatus_to_str(status));
    if(status == PCP_SUCCESS) {
        amxd_trans_set_value(cstring_t, &trans, "AssignedExternalIPAddress", external_ip);
        amxd_trans_set_value(uint32_t, &trans, "AssignedExternalPort", external_port);
    }
    rv = amxd_trans_apply(&trans, get_dm());
    when_false_trace(rv == amxd_status_ok, exit, ERROR, "Transaction failed");

    if(status == PCP_SUCCESS) {
        inmap_t* map = (inmap_t*) obj->priv;
        if(!map->firewall_opened) {
            amxd_object_t* server_obj = get_server_by_mapping(obj);
            amxd_object_t* client_obj = get_client_by_server(server_obj);
            const char* internal_ip = object_da_string(obj, "ThirdPartyAddress"); // todo check if empty
            const char* interface = object_da_string(client_obj, "WANInterface");
            uint32_t internal_port = amxd_object_get_value(uint32_t, obj, "InternalPort", NULL);
            int protocol = amxd_object_get_value(uint32_t, obj, "ProtocolNumber", NULL);
            bool retval = false;

            retval = open_firewall(mid, internal_ip, internal_port, protocol, interface);
            if(!retval) {
                SAH_TRACEZ_ERROR(ME, "Failed to open firewall for InboundMapping[%s]", mid);
            }
            map->firewall_opened = true;
        }
    } else {
        inmap_t* map = (inmap_t*) obj->priv;
        if(map->firewall_opened) {
            close_firewall(mid);
            map->firewall_opened = false;
        }
    }

exit:
    amxd_trans_clean(&trans);
    return 0;
}

static void load_mod_core(void) {
    amxm_module_t* mod = NULL;

    SAH_TRACEZ_NOTICE(ME, "Load module[core]");

    // methods that can be called from modules
    amxm_module_register(&mod, NULL, "core");
    amxm_module_add_function(mod, "event-loop-add-fd", event_loop_add_fd);
    amxm_module_add_function(mod, "map-state-changed", inboundmapping_state_changed);
}

static bool load_mod_pcp(void) {
    amxm_shared_object_t* so = NULL;
    const char* path = GETP_CHAR(get_config(), "modules.mod-pcp");
    int rv = -1;

    SAH_TRACEZ_NOTICE(ME, "Load module[%s]", path);

    rv = amxm_so_open(&so, "pcp", path);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to load module[%s]", path);
        goto exit;
    }

exit:
    return rv == 0;
}

static bool load_mod_firewall(void) {
    amxm_shared_object_t* so = NULL;
    const char* path = GETP_CHAR(get_config(), "modules.mod-firewall");
    int rv = -1;

    SAH_TRACEZ_NOTICE(ME, "Load module[%s]", path);

    rv = amxm_so_open(&so, "fw", path);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to load module[%s]", path);
        goto exit;
    }

exit:
    return rv == 0;
}

static void get_values_from_mod_pcp(void) {
    amxc_var_t args;
    amxc_var_t ret;
    amxd_trans_t trans;
    amxd_status_t retval = amxd_status_unknown_error;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_pathf(&trans, "PCP");

    rv = amxm_execute_function("pcp", "pcp", "supported-versions", &args, &ret);
    if(rv == 0) {
        amxd_trans_set_value(cstring_t, &trans, "SupportedVersions", GET_CHAR(&ret, NULL));
    }

    rv = amxm_execute_function("pcp", "pcp", "supported-options", &args, &ret);
    if(rv == 0) {
        amxd_trans_set_value(cstring_t, &trans, "OptionList", GET_CHAR(&ret, NULL));
    }

    retval = amxd_trans_apply(&trans, get_dm());
    when_false_trace(retval == amxd_status_ok, exit, ERROR, "Transaction failed");

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxd_trans_clean(&trans);
}

static int init(amxd_dm_t* dm, amxo_parser_t* parser) {
    pcp_dm = dm;
    pcp_parser = parser;
    netmodel_initialize();
    ares_library_init(ARES_LIB_INIT_ALL);
    amxc_var_init(&read_handlers);
    amxc_var_set_type(&read_handlers, AMXC_VAR_ID_HTABLE);
    load_mod_core();
    load_mod_pcp();
    load_mod_firewall();
    get_values_from_mod_pcp();
    return 0;
}

static int cleanup(void) {
    amxm_close_all();
    amxc_var_clean(&read_handlers);
    ares_library_cleanup();
    netmodel_cleanup();
    pcp_dm = NULL;
    pcp_parser = NULL;
    return 0;
}

int _pcp_main(int reason,
              amxd_dm_t* dm,
              amxo_parser_t* parser) {
    int retval = 0;

    switch(reason) {
    case 0:     // START
        retval = init(dm, parser);
        break;
    case 1:     // STOP
        retval = cleanup();
        break;
    }

    return retval;
}
