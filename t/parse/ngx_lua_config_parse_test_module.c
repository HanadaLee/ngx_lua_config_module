
/*
 * Copyright (C) Hanada
 */


#include <ngx_config.h>
#include <ngx_core.h>
#include "ngx_lua_config_parse.h"


static char *ngx_lua_config_parse_test(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);


static ngx_command_t  ngx_lua_config_parse_test_commands[] = {

    { ngx_string("lua_config_test_parse"),
      NGX_MAIN_CONF|NGX_DIRECT_CONF|NGX_CONF_TAKE3,
      ngx_lua_config_parse_test,
      0,
      0,
      NULL },

      ngx_null_command
};


static ngx_core_module_t  ngx_lua_config_parse_test_ctx = {
    ngx_string("lua_config_parse_test"),
    NULL,
    NULL
};


ngx_module_t  ngx_lua_config_parse_test_module = {
    NGX_MODULE_V1,
    &ngx_lua_config_parse_test_ctx,         /* module context */
    ngx_lua_config_parse_test_commands,     /* module directives */
    NGX_CORE_MODULE,                        /* module type */
    NULL,                                   /* init master */
    NULL,                                   /* init module */
    NULL,                                   /* init process */
    NULL,                                   /* init thread */
    NULL,                                   /* exit thread */
    NULL,                                   /* exit process */
    NULL,                                   /* exit master */
    NGX_MODULE_V1_PADDING
};


static char *
ngx_lua_config_parse_test(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    u_char       buf[NGX_INT64_LEN];
    int64_t      n;
    ngx_str_t   *v, out;
    ngx_uint_t   mode;

    v = cf->args->elts;
    out.data = buf;

    if (ngx_strcmp(v[1].data, "int") == 0) {
        if (ngx_lua_config_parse_int(&v[2], &n) != NGX_OK) {
            return "invalid value";
        }

        out.len = ngx_sprintf(buf, "%L", n) - buf;

    } else if (ngx_strcmp(v[1].data, "access") == 0) {
        if (ngx_lua_config_parse_access(cf, &v[2], &mode) != NGX_OK) {
            return "invalid value";
        }

        out.len = ngx_sprintf(buf, "%ui", mode) - buf;

    } else if (ngx_strcmp(v[1].data, "path") == 0) {
        out = v[2];

        if (ngx_lua_config_parse_path(cf->pool, &cf->cycle->prefix, &out)
            != NGX_OK)
        {
            return "invalid value";
        }

    } else {
        return NGX_CONF_ERROR;
    }

    if (out.len != v[3].len
        || ngx_strncmp(out.data, v[3].data, out.len) != 0)
    {
        return "unexpected slot value";
    }

    return NGX_CONF_OK;
}
