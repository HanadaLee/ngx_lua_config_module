
/*
 * Copyright (C) Hanada
 */


#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_stream.h>
#include "ngx_stream_lua_api.h"
#include "ngx_lua_config_record.h"

#if (NGX_EXPR)
#include <ngx_stream_expr_module.h>
#endif


static void *ngx_stream_lua_config_create_main_conf(ngx_conf_t *cf);
static char *ngx_stream_lua_config_init_main_conf(ngx_conf_t *cf, void *conf);
static void *ngx_stream_lua_config_create_srv_conf(ngx_conf_t *cf);
static char *ngx_stream_lua_config_merge_srv_conf(ngx_conf_t *cf, void *parent,
    void *child);
static char *ngx_stream_lua_config_schema(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
static char *ngx_stream_lua_config_directive(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
static char *ngx_stream_lua_config_upstream(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);

static ngx_command_t  ngx_stream_lua_config_commands[] = {

    { ngx_string("lua_config_schema"),
      NGX_STREAM_MAIN_CONF|NGX_CONF_BLOCK|NGX_CONF_TAKE1,
      ngx_stream_lua_config_schema,
      NGX_STREAM_MAIN_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_config"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF
#if (NGX_EXPR)
      |NGX_STREAM_MAIN_WHEN_CONF|NGX_STREAM_SRV_WHEN_CONF
#endif
      |NGX_CONF_1MORE,
      ngx_stream_lua_config_directive,
      NGX_STREAM_SRV_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_config_hash_max_size"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_STREAM_SRV_CONF_OFFSET,
      offsetof(ngx_lua_config_scope_t, max_size),
      NULL },

    { ngx_string("lua_config_hash_bucket_size"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_STREAM_SRV_CONF_OFFSET,
      offsetof(ngx_lua_config_scope_t, bucket_size),
      NULL },

    { ngx_string("lua_upstream"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_BLOCK|NGX_CONF_TAKE1,
      ngx_stream_lua_config_upstream,
      NGX_STREAM_SRV_CONF_OFFSET,
      0,
      NULL },

    ngx_lua_config_schema_commands,

      ngx_null_command
};


static ngx_stream_module_t  ngx_stream_lua_config_module_ctx = {
    NULL,                                    /* preconfiguration */
    NULL,                                    /* postconfiguration */
    ngx_stream_lua_config_create_main_conf,  /* create main configuration */
    ngx_stream_lua_config_init_main_conf,    /* init main configuration */
    ngx_stream_lua_config_create_srv_conf,   /* create srv configuration */
    ngx_stream_lua_config_merge_srv_conf     /* merge srv configuration */
};


ngx_module_t  ngx_stream_lua_config_module = {
    NGX_MODULE_V1,
    &ngx_stream_lua_config_module_ctx,     /* module context */
    ngx_stream_lua_config_commands,        /* module directives */
    NGX_STREAM_MODULE,                     /* module type */
    NULL,                                  /* init master */
    NULL,                                  /* init module */
    NULL,                                  /* init process */
    NULL,                                  /* init thread */
    NULL,                                  /* exit thread */
    NULL,                                  /* exit process */
    NULL,                                  /* exit master */
    NGX_MODULE_V1_PADDING
};


static void *
ngx_stream_lua_config_compile(ngx_conf_t *cf, ngx_str_t *value)
{
    ngx_stream_complex_value_t          *cv;
    ngx_stream_compile_complex_value_t   ccv;

    cv = ngx_palloc(cf->pool, sizeof(*cv));
    if (cv == NULL) {
        return NULL;
    }

    ngx_memzero(&ccv, sizeof(ccv));
    ccv.cf = cf;
    ccv.value = value;
    ccv.complex_value = cv;
    if (ngx_stream_compile_complex_value(&ccv) != NGX_OK) {
        return NULL;
    }

    return cv;
}


static void *
ngx_stream_lua_config_create_main_conf(ngx_conf_t *cf)
{
    return ngx_lua_config_main_create(cf, 1, ngx_stream_lua_config_compile);
}


static char *
ngx_stream_lua_config_init_main_conf(ngx_conf_t *cf, void *conf)
{
    ngx_lua_config_scope_t  *scope;

    scope = ngx_stream_conf_get_module_srv_conf(cf,
                                                ngx_stream_lua_config_module);

    return ngx_lua_config_init_main(cf, conf, scope);
}


static void *
ngx_stream_lua_config_create_srv_conf(ngx_conf_t *cf)
{
    return ngx_lua_config_create_scope(cf);
}


static char *
ngx_stream_lua_config_merge_srv_conf(ngx_conf_t *cf, void *parent, void *child)
{
    return ngx_lua_config_scope_init(cf, child, parent);
}


static char *
ngx_stream_lua_config_schema(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    return ngx_lua_config_schema_block(cf, conf);
}


static char *
ngx_stream_lua_config_directive(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_uint_t              type, id, context;
    ngx_lua_config_main_t  *main;

    main = ngx_stream_conf_get_module_main_conf(cf,
                                                ngx_stream_lua_config_module);
    type = cf->cmd_type;
    id = NGX_LUA_CONFIG_UNCONDITIONAL;

#if (NGX_EXPR)
    id = ngx_expr_get_associated_when_id(cf);
    if (id != NGX_LUA_CONFIG_UNCONDITIONAL) {
        type = ngx_stream_expr_from_when_cmd_type(type);
    }
#endif

    if (type == NGX_STREAM_MAIN_CONF) {
        context = NGX_LUA_CONFIG_TOP;
    } else if (type == NGX_STREAM_SRV_CONF) {
        context = NGX_LUA_CONFIG_SERVER;
    } else {
        context = NGX_LUA_CONFIG_LOCATION;
    }

    return ngx_lua_config_set(cf, main, conf, context, id, 1);
}


static char *
ngx_stream_lua_config_upstream(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_lua_config_main_t  *main;

    main = ngx_stream_conf_get_module_main_conf(cf,
                                                ngx_stream_lua_config_module);

    return ngx_lua_config_group_block(cf, main, conf);
}


static ngx_int_t
ngx_stream_lua_config_eval(void *request, void *script, ngx_str_t *value)
{
    return ngx_stream_complex_value(request, script, value);
}


static ngx_int_t
ngx_stream_lua_config_match(void *request, ngx_uint_t condition)
{
#if (NGX_EXPR)
    return request != NULL && ngx_stream_expr_get_result(request, condition)
                              == NGX_EXPR_WHEN_HIT;
#else
    return 0;
#endif
}


int
ngx_stream_lua_config_ffi_has_connection(ngx_stream_lua_request_t *r)
{
    return r->connection->fd != (ngx_socket_t) -1;
}


ngx_lua_config_main_t *
ngx_stream_lua_config_ffi_main(ngx_stream_lua_request_t *r)
{
    if (r) {
        return ngx_stream_get_module_main_conf(r->session,
                                               ngx_stream_lua_config_module);
    }

    /* init_by_lua runs with its own configuration cycle installed. */
    return ngx_stream_cycle_get_module_main_conf(ngx_cycle,
                                                 ngx_stream_lua_config_module);
}


ngx_lua_config_rule_t *
ngx_stream_lua_config_ffi_bind(ngx_lua_config_main_t *main, u_char *name,
    size_t len, int upstream, int *flags)
{
    ngx_str_t               key;
    ngx_lua_config_rule_t  *rule;

    key.data = name;
    key.len = len;
    rule = ngx_lua_config_index_find(&main->names[upstream != 0], &key);
    if (rule) {
        flags[0] = rule->mode;
        flags[1] = rule->key_type;
        flags[2] = rule->nocase;
        flags[3] = rule->fixed;
    }

    return rule;
}


ngx_lua_config_scope_t *
ngx_stream_lua_config_ffi_scope(ngx_stream_lua_request_t *r,
    ngx_lua_config_rule_t *rule)
{
    if (r) {
        return ngx_stream_get_module_srv_conf(r->session,
                                              ngx_stream_lua_config_module);
    }

    return rule->fixed ? rule->main->top : NULL;
}


ngx_lua_config_scope_t *
ngx_stream_lua_config_ffi_group(ngx_stream_lua_request_t *r, u_char *name,
    size_t len)
{
    ngx_str_t                key;
    ngx_lua_config_scope_t  *scope;

    if (r == NULL) {
        return NULL;
    }

    key.data = name;
    key.len = len;
    scope = ngx_stream_get_module_srv_conf(r->session,
                                           ngx_stream_lua_config_module);

    return ngx_lua_config_group_find(scope, &key);
}


ngx_lua_config_record_t *
ngx_stream_lua_config_ffi_select(ngx_stream_lua_request_t *r,
    ngx_lua_config_scope_t *scope, ngx_lua_config_rule_t *rule, u_char *data,
    size_t len)
{
    ngx_str_t  key;

    key.data = data;
    key.len = len;

    if (scope == NULL) {
        scope = ngx_stream_lua_config_ffi_scope(r, rule);
        if (scope == NULL) {
            return NULL;
        }
    }

    return ngx_lua_config_first(scope, rule, data ? &key : NULL,
                                r ? r->session : NULL,
                                ngx_stream_lua_config_match);
}


ngx_lua_config_record_t *
ngx_stream_lua_config_ffi_hit(ngx_stream_lua_request_t *r,
    ngx_lua_config_record_t *rec, int keyed)
{
    for (/* void */; rec; rec = keyed ? rec->next_key : rec->next) {
        if (rec->condition == NGX_LUA_CONFIG_UNCONDITIONAL
            || ngx_stream_lua_config_match(r ? r->session : NULL,
                                           rec->condition))
        {
            return rec;
        }
    }

    return NULL;
}


int
ngx_stream_lua_config_ffi_read(ngx_stream_lua_request_t *r,
    ngx_lua_config_record_t *record, ngx_uint_t slot, size_t item,
    ngx_lua_config_value_t *out)
{
    return ngx_lua_config_read(r ? r->session : NULL,
                               r ? r->session->connection->pool : NULL,
                               record->layout->prefix,
                               ngx_stream_lua_config_eval, record, slot, item,
                               out);
}


int
ngx_stream_lua_config_ffi_matches(ngx_stream_lua_request_t *r,
    ngx_lua_config_record_t *rec)
{
    return rec->condition == NGX_LUA_CONFIG_UNCONDITIONAL
           || ngx_stream_lua_config_match(r ? r->session : NULL,
                                          rec->condition);
}
