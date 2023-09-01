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
#include <amxut/amxut_bus.h>

#include "dm_pcp.h"
#include "pcp.h"
#include "test_start_stop.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_setup(void** state) {
    amxut_bus_setup(state);
    pcp_unit_test_setup(&dm, &parser, NULL);

    assert_int_equal(_pcp_main(0, dm, parser), 0);

    amxp_sigmngr_emit_signal(&dm->sigmngr, "app:start", NULL);
    handle_events();

    return 0;
}

int test_teardown(void** state) {
    assert_int_equal(_pcp_main(1, dm, parser), 0);

    pcp_unit_test_teardown();
    amxut_bus_teardown(state);

    return 0;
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
    amxd_trans_set_value(bool, &trans, "Enable", true);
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
    nas_t add_server[] = {
        {.clientid = "client-1", .id = "server-1", .ip_address = "2a00:1450:4007:816::200e", .port = 5351},
    };
    amxc_var_t* s1 = new_add_server(&add_server[0]);

    print_message("add 'PCP.Client.client-1.Server.server-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server");
    amxd_trans_add_inst(&trans, 0, "server-1");
    amxd_trans_set_value(cstring_t, &trans, "Origin", "DHCPv6");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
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
    amxc_var_delete(&s1);
    free(status);
    free(inuse);
    free(others);
}

void test_add_inboundmapping(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 0, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = new_add_map(&add_map[0]);
    nsp_t pinhole[] = {
        {.id = "map-1", .destination_port = 0, .enable = true, .interface = "Device.IP.Interface.2.", .internal_client = "192.168.0.228", .origin = "System", .protocol = 1}, // bug protocol == 1 ?
    };
    amxc_var_t* p1 = new_set_pinhole(&pinhole[0]);

    print_message("add 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping");
    amxd_trans_add_inst(&trans, 0, "map-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "ThirdPartyAddress", "192.168.0.228");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_map, args, map_equal_check, m1);
    expect_check(unit_tests_set_pinhole, args, pinhole_equal_check, p1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    amxd_trans_clean(&trans);
    amxc_var_delete(&m1);
    amxc_var_delete(&p1);
    free(status);
}

void test_add_filter(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 0, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = NULL;
    amxc_var_t* f1 = NULL;

    amxc_var_new(&add_map[0].filters);
    amxc_var_set_type(add_map[0].filters, AMXC_VAR_ID_LIST);
    f1 = amxc_var_add(amxc_htable_t, add_map[0].filters, NULL);
    amxc_var_add_key(cstring_t, f1, "ipaddress", "");
    amxc_var_add_key(uint32_t, f1, "port", 0);
    amxc_var_add_key(uint32_t, f1, "prefix", 128);
    m1 = new_add_map(&add_map[0]);

    print_message("add 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter");
    amxd_trans_add_inst(&trans, 0, "filter-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_map, args, map_equal_check, m1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    amxd_trans_clean(&trans);
    amxc_var_delete(&m1);
    amxc_var_delete(&add_map[0].filters);
    free(status);
}

void test_change_filter(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 0, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = NULL;
    amxc_var_t* f1 = NULL;

    amxc_var_new(&add_map[0].filters);
    amxc_var_set_type(add_map[0].filters, AMXC_VAR_ID_LIST);
    f1 = amxc_var_add(amxc_htable_t, add_map[0].filters, NULL);
    amxc_var_add_key(cstring_t, f1, "ipaddress", "");
    amxc_var_add_key(uint32_t, f1, "port", 0);
    amxc_var_add_key(uint32_t, f1, "prefix", 24);
    m1 = new_add_map(&add_map[0]);

    print_message("change parameter PrefixLength of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.Filter.filter-1");
    amxd_trans_set_value(uint32_t, &trans, "PrefixLength", 24);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_map, args, map_equal_check, m1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    amxd_trans_clean(&trans);
    amxc_var_delete(&m1);
    amxc_var_delete(&add_map[0].filters);
    free(status);
}

void test_change_inboundmapping(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 60, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = NULL;
    amxc_var_t* f1 = NULL;

    amxc_var_new(&add_map[0].filters);
    amxc_var_set_type(add_map[0].filters, AMXC_VAR_ID_LIST);
    f1 = amxc_var_add(amxc_htable_t, add_map[0].filters, NULL);
    amxc_var_add_key(cstring_t, f1, "ipaddress", "");
    amxc_var_add_key(uint32_t, f1, "port", 0);
    amxc_var_add_key(uint32_t, f1, "prefix", 24);
    m1 = new_add_map(&add_map[0]);

    print_message("change parameter Lifetime of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1");
    amxd_trans_set_value(uint32_t, &trans, "Lifetime", 60);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_map, args, map_equal_check, m1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should still be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");

    amxd_trans_clean(&trans);
    amxc_var_delete(&m1);
    amxc_var_delete(&add_map[0].filters);
    free(status);
}

void test_change_server(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* s1_b = new_remove_server("server-1");
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 60, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = NULL;
    amxc_var_t* f1 = NULL;
    nas_t add_server[] = {
        {.clientid = "client-1", .id = "server-1", .ip_address = "2a00:1450:4007:816::200e", .port = 5351},
    };
    amxc_var_t* s1 = NULL;
    amxc_var_t* p1_b = new_delete_pinhole("map-1");
    nsp_t pinhole[] = {
        {.id = "map-1", .destination_port = 0, .enable = true, .interface = "Device.IP.Interface.2.", .internal_client = "192.168.0.228", .origin = "System", .protocol = 1}, // bug protocol == 1 ?
    };
    amxc_var_t* p1 = new_set_pinhole(&pinhole[0]);

    amxc_var_new(&add_map[0].filters);
    amxc_var_set_type(add_map[0].filters, AMXC_VAR_ID_LIST);
    f1 = amxc_var_add(amxc_htable_t, add_map[0].filters, NULL);
    amxc_var_add_key(cstring_t, f1, "ipaddress", "");
    amxc_var_add_key(uint32_t, f1, "port", 0);
    amxc_var_add_key(uint32_t, f1, "prefix", 24);
    m1 = new_add_map(&add_map[0]);
    add_server[0].maps = GET_ARG(m1, "map");
    amxc_var_take_it(add_server[0].maps); // hack to reuse new_add_map for new_add_server
    amxc_var_delete(&m1);
    s1 = new_add_server(&add_server[0]);

    print_message("disable 'PCP.Client.client-1.Server.server-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    expect_check(unit_tests_delete_pinhole, args, pinhole_equal_check, p1_b);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Disabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("enable 'PCP.Client.client-1.Server.server-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    expect_check(unit_tests_set_pinhole, args, pinhole_equal_check, p1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    amxc_var_delete(&s1_b);
    amxc_var_delete(&add_map[0].filters);
    amxc_var_delete(&add_server[0].maps);
    amxc_var_delete(&s1);
    amxc_var_delete(&p1);
    amxc_var_delete(&p1_b);
    amxd_trans_clean(&trans);
}

void test_change_client(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* map = NULL;
    char* status = NULL;
    amxc_var_t* s1_b = new_remove_server("server-1");
    nam_t add_map[] = {
        {.id = "server-1", .mapid = "map-1", .lifetime = 60, .port = 0, .protocol = -1, .third_party_address = "192.168.0.228"},
    };
    amxc_var_t* m1 = NULL;
    amxc_var_t* f1 = NULL;
    nas_t add_server[] = {
        {.clientid = "client-1", .id = "server-1", .ip_address = "2a00:1450:4007:816::200e", .port = 5351},
    };
    amxc_var_t* s1 = NULL;
    amxc_var_t* p1_b = new_delete_pinhole("map-1");
    nsp_t pinhole[] = {
        {.id = "map-1", .destination_port = 0, .enable = true, .interface = "Device.IP.Interface.2.", .internal_client = "192.168.0.228", .origin = "System", .protocol = 1}, // bug protocol == 1 ?
    };
    amxc_var_t* p1 = new_set_pinhole(&pinhole[0]);

    amxc_var_new(&add_map[0].filters);
    amxc_var_set_type(add_map[0].filters, AMXC_VAR_ID_LIST);
    f1 = amxc_var_add(amxc_htable_t, add_map[0].filters, NULL);
    amxc_var_add_key(cstring_t, f1, "ipaddress", "");
    amxc_var_add_key(uint32_t, f1, "port", 0);
    amxc_var_add_key(uint32_t, f1, "prefix", 24);
    m1 = new_add_map(&add_map[0]);
    add_server[0].maps = GET_ARG(m1, "map");
    amxc_var_take_it(add_server[0].maps); // hack to reuse new_add_map for new_add_server
    amxc_var_delete(&m1);
    s1 = new_add_server(&add_server[0]);

    print_message("disable 'PCP.Client.client-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    expect_check(unit_tests_delete_pinhole, args, pinhole_equal_check, p1_b);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Disabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("enable 'PCP.Client.client-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    expect_check(unit_tests_set_pinhole, args, pinhole_equal_check, p1);
    handle_events();

    print_message("status of 'PCP.Client.client-1.Server.server-1.InboundMapping.map-1' should be Enabled\n");
    map = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-1.InboundMapping.map-1.");
    assert_non_null(map);
    status = amxd_object_get_value(cstring_t, map, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    amxd_trans_clean(&trans);
    amxc_var_delete(&s1_b);
    amxc_var_delete(&add_map[0].filters);
    amxc_var_delete(&add_server[0].maps);
    amxc_var_delete(&s1);
    amxc_var_delete(&p1);
    amxc_var_delete(&p1_b);
}

void test_remove_server(UNUSED void** state) {
    amxd_trans_t trans;
    amxc_var_t* p1_b = new_delete_pinhole("map-1");
    amxc_var_t* s1_b = new_remove_server("server-1");
    nrm_t map[] = {
        {.id = "server-1", .map_id = "map-1"},
    };
    amxc_var_t* m1_b = new_remove_map(&map[0]);

    print_message("remove instance 'PCP.Client.client-1.Server.server-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.");
    amxd_trans_del_inst(&trans, 0, "server-1");
    expect_check(unit_tests_remove_map, args, map_equal_check, m1_b);
    expect_check(unit_tests_delete_pinhole, args, pinhole_equal_check, p1_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();

    amxd_trans_clean(&trans);
    amxc_var_delete(&p1_b);
    amxc_var_delete(&s1_b);
    amxc_var_delete(&m1_b);
}

void test_add_disabled_server_and_then_enable_it(UNUSED void** state) {
    amxd_trans_t trans;
    nas_t add_server[] = {
        {.clientid = "client-1", .id = "server-2", .ip_address = "2a00:1450:4007:816::200e", .port = 5351},
    };
    amxc_var_t* s1 = new_add_server(&add_server[0]);

    print_message("add instance of 'PCP.Client.client-1.Server.' with parameter 'Enable == false'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.");
    amxd_trans_add_inst(&trans, 0, "server-2");
    amxd_trans_set_value(cstring_t, &trans, "Origin", "DHCPv6");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("change parameter 'PCP.Client.client-1.Server.server-2.Enable' to true\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.client-1.Server.server-2.");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    handle_events();
    amxd_trans_clean(&trans);

    amxd_trans_clean(&trans);
    amxc_var_delete(&s1);
}

void test_enable_and_disable_pcp(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* client = NULL;
    amxd_object_t* server = NULL;
    char* status = NULL;
    amxc_var_t* s1_b = new_remove_server("server-2");
    nas_t add_server[] = {
        {.clientid = "client-1", .id = "server-2", .ip_address = "2a00:1450:4007:816::200e", .port = 5351},
    };
    amxc_var_t* s1 = NULL;
    amxc_string_t pcp_enable;
    const char* prefix = vendor_prefix();
    assert_non_null(prefix);

    amxc_string_init(&pcp_enable, 0);
    amxc_string_setf(&pcp_enable, "%sEnable", prefix);

    print_message("add second PCP client instance\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client");
    amxd_trans_add_inst(&trans, 0, "client-2");
    amxd_trans_set_value(cstring_t, &trans, "WANInterface", "Device.IP.Interface.2.");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.' should be enabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-1.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    print_message("status of 'PCP.Client.client-2.' should be disabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-2.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("disable PCP\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.");
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_set_value(bool, &trans, amxc_string_get(&pcp_enable, 0), false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);

    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.' should be StackDisabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-1.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "StackDisabled");
    free(status);

    print_message("status of 'PCP.Client.client-2.' should be disabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-2.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    s1 = new_add_server(&add_server[0]);
    server = amxd_dm_findf(dm, "PCP.Client.client-1.Server.server-2.");
    assert_non_null(server);
    status = amxd_object_get_value(cstring_t, server, "Status", NULL);
    assert_string_equal(status, "Disabled");
    free(status);

    print_message("enable PCP\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.");
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_set_value(bool, &trans, amxc_string_get(&pcp_enable, 0), true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);

    handle_events();
    amxd_trans_clean(&trans);

    print_message("status of 'PCP.Client.client-1.' should be enabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-1.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Enabled");
    free(status);

    print_message("status of 'PCP.Client.client-2.' should be disabled\n");
    client = amxd_dm_findf(dm, "PCP.Client.client-2.");
    assert_non_null(client);
    status = amxd_object_get_value(cstring_t, client, "Status", NULL);
    assert_string_equal(status, "Disabled");

    print_message("remove client-2\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "PCP.Client.");
    amxd_trans_del_inst(&trans, 0, "client-2");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    handle_events();
    amxd_trans_clean(&trans);

    free(status);
    amxc_var_delete(&s1);
    amxc_var_delete(&s1_b);
    amxc_string_clean(&pcp_enable);
}