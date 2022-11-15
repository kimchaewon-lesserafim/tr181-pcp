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

#include <stdlib.h>
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <cmocka.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxo/amxo.h>
#include <amxm/amxm.h>

#include "dm_pcp.h"
#include "pcp.h"
#include "test_start_stop.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_setup(UNUSED void** state) {
    amxd_object_t* root = NULL;
    int retval = 0;
    const char* odl =
        "%config {"
        "    include-dirs = ["
        "        \"../../odl/\""
        "    ];"
        "    modules.mod-pcp = \"" MOD_PCP "\";"
        "    modules.mod-firewall = \"../common/modules/mod-fw-dummy.so\";"
        "}"
        "include \"tr181-pcp_definition.odl\";"
        "%define {"
        "}";

    assert_int_equal(amxd_dm_new(&dm), amxd_status_ok);
    assert_int_equal(amxo_parser_new(&parser), 0);

    root = amxd_dm_get_root(dm);
    assert_non_null(root);

    amxo_resolver_ftab_add(parser, "app_start", AMXO_FUNC(_app_start));
    amxo_resolver_ftab_add(parser, "debug_changed", AMXO_FUNC(_debug_changed));
    amxo_resolver_ftab_add(parser, "client_added", AMXO_FUNC(_client_added));
    amxo_resolver_ftab_add(parser, "client_changed", AMXO_FUNC(_client_changed));
    amxo_resolver_ftab_add(parser, "client_destroy", AMXO_FUNC(_client_destroy));
    amxo_resolver_ftab_add(parser, "server_added", AMXO_FUNC(_server_added));
    amxo_resolver_ftab_add(parser, "server_changed", AMXO_FUNC(_server_changed));
    amxo_resolver_ftab_add(parser, "server_nameoraddress_changed", AMXO_FUNC(_server_nameoraddress_changed));
    amxo_resolver_ftab_add(parser, "server_destroy", AMXO_FUNC(_server_destroy));
    amxo_resolver_ftab_add(parser, "inboundmapping_added", AMXO_FUNC(_inboundmapping_added));
    amxo_resolver_ftab_add(parser, "inboundmapping_changed", AMXO_FUNC(_inboundmapping_changed));
    amxo_resolver_ftab_add(parser, "inboundmapping_destroy", AMXO_FUNC(_inboundmapping_destroy));
    amxo_resolver_ftab_add(parser, "filter_added", AMXO_FUNC(_filter_added));
    amxo_resolver_ftab_add(parser, "filter_changed", AMXO_FUNC(_filter_changed));
    amxo_resolver_ftab_add(parser, "filter_destroy", AMXO_FUNC(_filter_destroy));

    test_init_dummy_dm(dm, parser);

    retval = amxo_parser_parse_string(parser, odl, root);
    printf("PARSER MESSAGE = %s\n", amxc_string_get(&parser->msg, 0));
    assert_int_equal(retval, 0);

    handle_events();

    return 0;
}

int test_teardown(UNUSED void** state) {
    test_clean_dummy_dm(dm, parser);

    amxo_parser_delete(&parser);
    amxd_dm_delete(&dm);

    return 0;
}

static amxc_var_t* get_pinhole_args(bool set) {
    amxc_var_t args;
    amxc_var_t* ret;
    const char* function = set ? "test_get_set_pinhole_args" : "test_get_delete_pinhole_args";

    amxc_var_init(&args);
    amxc_var_new(&ret);

    amxm_execute_function("fw", "fw", function, &args, ret);

    amxc_var_clean(&args);

    return ret;
}

#define assert_set_pinhole_not_called() do { \
        var = get_pinhole_args(true); \
        assert_int_equal(amxc_var_is_null(var), 1); \
        amxc_var_delete(&var); \
} while(0);

#define assert_delete_pinhole_not_called() do { \
        var = get_pinhole_args(false); \
        assert_int_equal(amxc_var_is_null(var), 1); \
        amxc_var_delete(&var); \
} while(0);

void test_can_start_plugin(UNUSED void** state) {
    assert_int_equal(_pcp_main(0, dm, parser), 0);
}

void test_add_client(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* client = NULL;
    char* status = NULL;

    print_message("add 'PCP.Client.client-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client");
    amxd_trans_add_inst(&trans, 0, "client-1");
    amxd_trans_set_value(cstring_t, &trans, "WANInterface", "Device.IP.Interface.2.");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.' should be Enabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-1.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Enabled");

    amxd_trans_clean(&trans);
    free(status);
}

void test_add_server(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* server = NULL;
    char* status = NULL;
    char* inuse = NULL;
    char* others = NULL;

    print_message("add 'PCP.Client.client-1.Server.server-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server");
    amxd_trans_add_inst(&trans, 0, "server-1");
    amxd_trans_set_value(cstring_t, &trans, "Origin", "DHCPv6");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.' should be Enabled\n");
    server = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.");
    assert_non_null(server);
    status = amxd_object_get_value(cstring_t, server, "Status", NULL);
    assert_string_equal(status, "Enabled");
    inuse = amxd_object_get_value(cstring_t, server, "ServerAddressInUse", NULL);
    assert_string_equal(inuse, "2a00:1450:4007:816::200e");
    others = amxd_object_get_value(cstring_t, server, "AdditionalServerAddresses", NULL);
    assert_string_equal(others, "");

    amxd_trans_clean(&trans);
    free(status);
    free(inuse);
    free(others);
}

void test_add_inboundmapping(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("add 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping");
    amxd_trans_add_inst(&trans, 0, "map-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "ThirdPartyAddress", "192.168.0.228");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    print_message("a firewall pinhole should have been added");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
    free(status);
}

void test_add_filter(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("add 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter");
    amxd_trans_add_inst(&trans, 0, "filter-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    print_message("a firewall pinhole should have been modified");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
    free(status);
}

void test_change_filter(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("change parameter PrefixLength of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1");
    amxd_trans_set_value(uint32_t, &trans, "PrefixLength", 24);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    print_message("a firewall pinhole should have been modified");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
    free(status);
}

void test_change_inboundmapping(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("change parameter Lifetime of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1");
    amxd_trans_set_value(uint32_t, &trans, "Lifetime", 60);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    print_message("a firewall pinhole should have been modified");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
    free(status);
}

void test_change_server(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("disable 'PCP.Client.client-1.Server.server-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Disabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("a firewall pinhole should have been removed");
    assert_set_pinhole_not_called();
    var = get_pinhole_args(false);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;

    print_message("enable 'PCP.Client.client-1.Server.server-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    print_message("a firewall pinhole should have been added");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
}

void test_change_client(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("disable 'PCP.Client.client-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Disabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("a firewall pinhole should have been removed");
    assert_set_pinhole_not_called();
    var = get_pinhole_args(false);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;

    print_message("enable 'PCP.Client.client-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    print_message("a firewall pinhole should have been added");
    var = get_pinhole_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 1);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "map-1");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_pinhole_not_called();

    amxd_trans_clean(&trans);
}

void test_can_stop_plugin(UNUSED void** state) {
    assert_int_equal(_pcp_main(1, dm, parser), 0);
}
