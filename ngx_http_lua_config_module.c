
/*
 * Copyright (C) Hanada
 */


#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>
#include "ngx_lua_config_record.h"

#if (NGX_EXPR)
#include <ngx_http_expr_module.h>
#endif


static void *ngx_http_lua_config_create_main_conf(ngx_conf_t *cf);
static char *ngx_http_lua_config_init_main_conf(ngx_conf_t *cf, void *conf);
static void *ngx_http_lua_config_create_loc_conf(ngx_conf_t *cf);
static char *ngx_http_lua_config_merge_loc_conf(ngx_conf_t *cf, void *parent,
    void *child);
static char *ngx_http_lua_config_schema(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
static char *ngx_http_lua_config_directive(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
static char *ngx_http_lua_config_upstream(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);

static ngx_command_t  ngx_http_lua_config_commands[] = {

    { ngx_string("lua_config_schema"),
      NGX_HTTP_MAIN_CONF|NGX_CONF_BLOCK|NGX_CONF_TAKE1,
      ngx_http_lua_config_schema,
      NGX_HTTP_MAIN_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_config"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF
#if (NGX_EXPR)
      |NGX_HTTP_MAIN_WHEN_CONF|NGX_HTTP_SRV_WHEN_CONF|NGX_HTTP_LOC_WHEN_CONF
#endif
      |NGX_CONF_1MORE,
      ngx_http_lua_config_directive,
      NGX_HTTP_LOC_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_config_hash_max_size"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_lua_config_scope_t, max_size),
      NULL },

    { ngx_string("lua_config_hash_bucket_size"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_lua_config_scope_t, bucket_size),
      NULL },

    { ngx_string("lua_upstream"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_CONF_BLOCK|NGX_CONF_TAKE1,
      ngx_http_lua_config_upstream,
      NGX_HTTP_LOC_CONF_OFFSET,
      0,
      NULL },

    ngx_lua_config_schema_commands,

      ngx_null_command
};


static ngx_http_module_t  ngx_http_lua_config_module_ctx = {
    NULL,                                    /* preconfiguration */
    NULL,                                    /* postconfiguration */
    ngx_http_lua_config_create_main_conf,    /* create main configuration */
    ngx_http_lua_config_init_main_conf,      /* init main configuration */
    NULL,                                    /* create server configuration */
    NULL,                                    /* merge server configuration */
    ngx_http_lua_config_create_loc_conf,     /* create loc configuration */
    ngx_http_lua_config_merge_loc_conf       /* merge loc configuration */
};


ngx_module_t  ngx_http_lua_config_module = {
    NGX_MODULE_V1,
    &ngx_http_lua_config_module_ctx,       /* module context */
    ngx_http_lua_config_commands,          /* module directives */
    NGX_HTTP_MODULE,                       /* module type */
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
ngx_http_lua_config_compile(ngx_conf_t *cf, ngx_str_t *value)
{
    ngx_http_complex_value_t          *cv;
    ngx_http_compile_complex_value_t   ccv;

    cv = ngx_palloc(cf->pool, sizeof(*cv));
    if (cv == NULL) {
        return NULL;
    }

    ngx_memzero(&ccv, sizeof(ccv));
    ccv.cf = cf;
    ccv.value = value;
    ccv.complex_value = cv;
    if (ngx_http_compile_complex_value(&ccv) != NGX_OK) {
        return NULL;
    }

    return cv;
}


static void *
ngx_http_lua_config_create_main_conf(ngx_conf_t *cf)
{
    return ngx_lua_config_main_create(cf, 0, ngx_http_lua_config_compile);
}


static char *
ngx_http_lua_config_init_main_conf(ngx_conf_t *cf, void *conf)
{
    ngx_lua_config_scope_t  *scope;

    scope = ngx_http_conf_get_module_loc_conf(cf, ngx_http_lua_config_module);

    return ngx_lua_config_init_main(cf, conf, scope);
}


static void *
ngx_http_lua_config_create_loc_conf(ngx_conf_t *cf)
{
    return ngx_lua_config_create_scope(cf);
}


static char *
ngx_http_lua_config_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child)
{
    return ngx_lua_config_scope_init(cf, child, parent);
}


static char *
ngx_http_lua_config_schema(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    return ngx_lua_config_schema_block(cf, conf);
}


static char *
ngx_http_lua_config_directive(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_uint_t              type, id, context;
    ngx_lua_config_main_t  *main;

    main = ngx_http_conf_get_module_main_conf(cf, ngx_http_lua_config_module);
    type = cf->cmd_type;
    id = NGX_LUA_CONFIG_UNCONDITIONAL;

#if (NGX_EXPR)
    id = ngx_expr_get_associated_when_id(cf);
    if (id != NGX_LUA_CONFIG_UNCONDITIONAL) {
        type = ngx_http_expr_from_when_cmd_type(type);
    }
#endif

    if (type == NGX_HTTP_MAIN_CONF) {
        context = NGX_LUA_CONFIG_TOP;
    } else if (type == NGX_HTTP_SRV_CONF) {
        context = NGX_LUA_CONFIG_SERVER;
    } else {
        context = NGX_LUA_CONFIG_LOCATION;
    }

    return ngx_lua_config_set(cf, main, conf, context, id, 1);
}


static char *
ngx_http_lua_config_upstream(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_lua_config_main_t  *main;

    main = ngx_http_conf_get_module_main_conf(cf, ngx_http_lua_config_module);

    return ngx_lua_config_group_block(cf, main, conf);
}


static ngx_int_t
ngx_http_lua_config_eval(void *request, void *script, ngx_str_t *value)
{
    ngx_http_request_t  *r = request;

    if (r->variables == NULL) {
        return NGX_ERROR;
    }

    return ngx_http_complex_value(r, script, value);
}


static ngx_int_t
ngx_http_lua_config_match(void *request, ngx_uint_t condition)
{
#if (NGX_EXPR)
    ngx_http_request_t  *r = request;

    if (r == NULL || r->variables == NULL) {
        return NGX_ERROR;
    }

    return ngx_http_expr_get_result(r, condition) == NGX_EXPR_WHEN_HIT;
#else
    return 0;
#endif
}


ngx_lua_config_main_t *
ngx_http_lua_config_ffi_main(ngx_http_request_t *r)
{
    if (r) {
        return ngx_http_get_module_main_conf(r, ngx_http_lua_config_module);
    }

    /* init_by_lua runs with its own configuration cycle installed. */
    return ngx_http_cycle_get_module_main_conf(ngx_cycle,
                                               ngx_http_lua_config_module);
}


ngx_lua_config_rule_t *
ngx_http_lua_config_ffi_bind(ngx_lua_config_main_t *main, u_char *name,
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
ngx_http_lua_config_ffi_scope(ngx_http_request_t *r,
    ngx_lua_config_rule_t *rule)
{
    if (r) {
        return ngx_http_get_module_loc_conf(r, ngx_http_lua_config_module);
    }

    return rule->fixed ? rule->main->top : NULL;
}


ngx_lua_config_scope_t *
ngx_http_lua_config_ffi_group(ngx_http_request_t *r, u_char *name, size_t len)
{
    ngx_str_t                key;
    ngx_lua_config_scope_t  *scope;

    if (r == NULL) {
        return NULL;
    }

    key.data = name;
    key.len = len;
    scope = ngx_http_get_module_loc_conf(r, ngx_http_lua_config_module);

    return ngx_lua_config_group_find(scope, &key);
}


int
ngx_http_lua_config_ffi_find(ngx_http_request_t *r,
    ngx_lua_config_scope_t *scope, ngx_lua_config_rule_t *rule, u_char *data,
    size_t len, ngx_lua_config_record_t **record)
{
    ngx_str_t  key;

    key.data = data;
    key.len = len;

    if (scope == NULL) {
        scope = ngx_http_lua_config_ffi_scope(r, rule);
        if (scope == NULL) {
            return NGX_DECLINED;
        }
    }

    return ngx_lua_config_first(scope, rule, data ? &key : NULL, r,
                                ngx_http_lua_config_match, record);
}


int
ngx_http_lua_config_ffi_next(ngx_http_request_t *r,
    ngx_lua_config_record_t *rec, int keyed, ngx_lua_config_record_t **record)
{
    return ngx_lua_config_next(rec, keyed, r,
                               ngx_http_lua_config_match, record);
}


int
ngx_http_lua_config_ffi_read(ngx_http_request_t *r,
    ngx_lua_config_record_t *record, ngx_uint_t slot, size_t item,
    ngx_lua_config_value_t *out)
{
    return ngx_lua_config_read(r, r ? r->pool : NULL, record->layout->prefix,
                               ngx_http_lua_config_eval, record, slot, item,
                               out);
}


int
ngx_http_lua_config_ffi_matches(ngx_http_request_t *r,
    ngx_lua_config_record_t *rec)
{
    if (rec->condition == NGX_LUA_CONFIG_UNCONDITIONAL) {
        return 1;
    }

    return ngx_http_lua_config_match(r, rec->condition);
}
