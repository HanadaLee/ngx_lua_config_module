
/*
 * Copyright (C) Hanada
 */


#ifndef DDEBUG
#define DDEBUG 0
#endif
#include "ddebug.h"


#include <ngx_core.h>
#include <ngx_stream.h>
#include <lauxlib.h>
#include "ngx_stream_lua_api.h"

#if (NGX_CONDITION)
#include <ngx_stream_condition_module.h>
#endif


ngx_module_t  ngx_stream_lua_config_module;


typedef struct {
    ngx_stream_complex_value_t *value;     /* complex value */
#if (NGX_CONDITION)
    ngx_condition_expr_id_t     expr_id;   /* associated expression */
#else
    ngx_stream_complex_value_t *filter;    /* filter complex value */
    ngx_uint_t                  negative;  /* negative filter */
#endif
} ngx_stream_lua_config_cmd_t;


typedef struct {
    ngx_str_t                   key;
    ngx_array_t                *cmds;
} ngx_stream_lua_config_keyval_t;


typedef struct {
    ngx_str_t                   host;
    ngx_uint_t                  port;
    ngx_uint_t                  level;
    ngx_uint_t                  weight;
    ngx_uint_t                  down;
} ngx_stream_lua_upstream_server_t;


typedef struct {
    ngx_str_t                   name;
    ngx_array_t                *servers;
    ngx_array_t                *keys;
} ngx_stream_lua_upstream_t;


typedef struct {
    ngx_str_t                   host;
    uintptr_t                   port;
    uintptr_t                   level;
    uintptr_t                   weight;
    uintptr_t                   down;
} ngx_lua_config_ffi_server_t;


typedef struct {
    ngx_str_t                   key;
    ngx_str_t                   value;
} ngx_lua_config_ffi_keyval_t;


typedef struct {
    ngx_array_t                *keys;      /* array of ngx_keyval_t */
} ngx_stream_lua_config_main_conf_t;


typedef struct {
    ngx_array_t                *keys;
    ngx_hash_t                  hash;
    ngx_array_t                *upstreams;
    ngx_hash_t                  upstream_hash;
    ngx_uint_t                  hash_max_size;
    ngx_uint_t                  hash_bucket_size;
} ngx_stream_lua_config_srv_conf_t;


static ngx_int_t ngx_stream_lua_config_add_variables(ngx_conf_t *cf);
static char *ngx_stream_lua_config_directive(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf);
static char *ngx_stream_lua_init_config_directive(ngx_conf_t *cf,
    ngx_command_t *cmd, void *conf);

static ngx_int_t ngx_stream_lua_config_get_value_internal(
    ngx_stream_session_t *s, u_char *name, size_t len, ngx_str_t *value);
static char *ngx_stream_lua_upstream_block(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
static char *ngx_stream_lua_upstream(ngx_conf_t *cf,
    ngx_command_t *dummy, void *conf);

static void *ngx_stream_lua_config_create_main_conf(ngx_conf_t *cf);
static void *ngx_stream_lua_config_create_srv_conf(ngx_conf_t *cf);
static char *ngx_stream_lua_config_merge_srv_conf(ngx_conf_t *cf, void *parent,
    void *child);

static ngx_int_t ngx_stream_lua_config_init(ngx_conf_t *cf);

static int ngx_stream_lua_config_create_module(lua_State *L);
static int ngx_stream_lua_config_get_config(lua_State *L);
static int ngx_stream_lua_config_get_upstream(lua_State *L);
static int ngx_stream_lua_get_init_configs(lua_State *L);

static int ngx_stream_lua_upstream_key_cmp(const void *a, const void *b);

static ngx_int_t ngx_stream_lua_config_prefix_variable(ngx_stream_session_t *s,
    ngx_stream_variable_value_t *v, uintptr_t data);

int ngx_stream_lua_config_ffi_get(ngx_stream_lua_request_t *r,
    const u_char *name, size_t name_len, u_char **value, size_t *value_len,
    char **err);
int ngx_stream_lua_config_ffi_get_init_configs(
    ngx_lua_config_ffi_keyval_t *configs, size_t *config_count, char **err);
int ngx_stream_lua_config_ffi_get_upstream(ngx_stream_lua_request_t *r,
    const u_char *name, size_t name_len,
    ngx_lua_config_ffi_server_t *servers, size_t *server_count,
    ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
    u_char *crc32, size_t crc32_len, char **err);


static ngx_command_t  ngx_stream_lua_config_commands[] = {

    { ngx_string("lua_config"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF
#if (NGX_CONDITION)
                           |NGX_STREAM_MAIN_WHEN_CONF
                           |NGX_STREAM_SRV_WHEN_CONF
#endif
                           |NGX_CONF_2MORE,
      ngx_stream_lua_config_directive,
      NGX_STREAM_SRV_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_config_hash_max_size"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_STREAM_SRV_CONF_OFFSET,
      offsetof(ngx_stream_lua_config_srv_conf_t, hash_max_size),
      NULL },

    { ngx_string("lua_config_hash_bucket_size"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_num_slot,
      NGX_STREAM_SRV_CONF_OFFSET,
      offsetof(ngx_stream_lua_config_srv_conf_t, hash_bucket_size),
      NULL },

    { ngx_string("lua_upstream"),
      NGX_STREAM_MAIN_CONF|NGX_STREAM_SRV_CONF|NGX_CONF_BLOCK|NGX_CONF_TAKE1,
      ngx_stream_lua_upstream_block,
      NGX_STREAM_SRV_CONF_OFFSET,
      0,
      NULL },

    { ngx_string("lua_init_config"),
      NGX_STREAM_MAIN_CONF|NGX_CONF_2MORE,
      ngx_stream_lua_init_config_directive,
      NGX_STREAM_MAIN_CONF_OFFSET,
      0,
      NULL },

      ngx_null_command
};


static ngx_stream_module_t  ngx_stream_lua_config_module_ctx = {
    ngx_stream_lua_config_add_variables,     /* preconfiguration */
    ngx_stream_lua_config_init,              /* postconfiguration */
    ngx_stream_lua_config_create_main_conf,  /* create main configuration */
    NULL,                                    /* init main configuration */
    ngx_stream_lua_config_create_srv_conf,   /* create server configuration */
    ngx_stream_lua_config_merge_srv_conf,    /* merge server configuration */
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


static ngx_stream_variable_t  ngx_stream_lua_config_vars[] = {

    { ngx_string("lua_config_"), NULL, ngx_stream_lua_config_prefix_variable,
    0, NGX_STREAM_VAR_NOCACHEABLE|NGX_STREAM_VAR_PREFIX, 0 },

      ngx_stream_null_variable
};


static ngx_int_t
ngx_stream_lua_config_add_variables(ngx_conf_t *cf)
{
    ngx_stream_variable_t  *var, *v;

    for (v = ngx_stream_lua_config_vars; v->name.len; v++) {
        var = ngx_stream_add_variable(cf, &v->name, v->flags);
        if (var == NULL) {
            return NGX_ERROR;
        }

        var->get_handler = v->get_handler;
        var->data = v->data;
    }

    return NGX_OK;
}


static ngx_int_t
ngx_stream_lua_config_prefix_variable(ngx_stream_session_t *s,
    ngx_stream_variable_value_t *v, uintptr_t data)
{
    ngx_str_t  *name = (ngx_str_t *) data;

    u_char     *lua_config;
    size_t      len;
    ngx_str_t   value;
    ngx_int_t   rc;

    len = name->len - (sizeof("lua_config_") - 1);
    lua_config = name->data + sizeof("lua_config_") - 1;

    if (len == 0) {
        v->not_found = 1;
        return NGX_OK;
    }

    rc = ngx_stream_lua_config_get_value_internal(s, lua_config, len, &value);
    if (rc == NGX_ERROR) {
        return NGX_ERROR;
    }

    if (rc != NGX_OK) {
        v->not_found = 1;
        return NGX_OK;
    }

    v->data = value.data;
    v->len = value.len;
    v->valid = 1;
    v->no_cacheable = 0;
    v->not_found = 0;

    return NGX_OK;
}


static ngx_int_t
ngx_stream_lua_config_init(ngx_conf_t *cf)
{
    if (ngx_stream_lua_add_package_preload(cf, "ngx.lua_config",
                                           ngx_stream_lua_config_create_module)
        != NGX_OK)
    {
        return NGX_ERROR;
    }

    return NGX_OK;
}


static char *
ngx_stream_lua_init_config_directive(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf)
{
    ngx_stream_lua_config_main_conf_t  *lmcf = conf;

    ngx_str_t                        *value;
    u_char                           *p;
    ngx_keyval_t                     *kv;
    ngx_uint_t                        i, last;
    ngx_str_t                         separator;

    value = cf->args->elts;

    if (value[1].len == 0) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "lua_init_config directive name cannot be empty");
        return NGX_CONF_ERROR;
    }

    for (p = value[1].data; p < value[1].data + value[1].len; p++) {
        if (!((*p >= '0' && *p <= '9')
              || (*p >= 'a' && *p <= 'z')
              || *p == '_'))
        {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid character in lua_init_config "
                               "directive name \"%V\"", &value[1]);
            return NGX_CONF_ERROR;
        }
    }

    if (lmcf->keys == NULL) {
        lmcf->keys = ngx_array_create(cf->pool, 4,
                                      sizeof(ngx_keyval_t));
        if (lmcf->keys == NULL) {
            return NGX_CONF_ERROR;
        }
    }

    /* check for duplicate key: error on conflict */
    kv = lmcf->keys->elts;
    for (i = 0; i < lmcf->keys->nelts; i++) {
        if (value[1].len == kv[i].key.len
            && ngx_strncmp(value[1].data, kv[i].key.data, value[1].len) == 0)
        {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "duplicate lua_init_config \"%V\"",
                               &value[1]);
            return NGX_CONF_ERROR;
        }
    }

    kv = ngx_array_push(lmcf->keys);
    if (kv == NULL) {
        return NGX_CONF_ERROR;
    }

    kv->key = value[1];

    last = cf->args->nelts - 1;

    separator.len = 1;

    /* check for separator= */
    if (last >= 3
        && ngx_strncmp(value[last].data, "separator=", 10) == 0)
    {
        if (value[last].len != 11) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid separator: \"%V\"",
                               &value[last]);
            return NGX_CONF_ERROR;
        }

        separator.data = value[last].data + 10;
        last--;

    } else {
        separator.data = (u_char *) ",";
    }

    /* join value[2..last] with separator */
    if (last == 2) {
        kv->value = value[2];

    } else {
        kv->value.len = last - 2;

        for (i = 2; i <= last; i++) {
            kv->value.len += value[i].len;
        }

        p = ngx_pnalloc(cf->pool, kv->value.len);
        if (p == NULL) {
            return NGX_CONF_ERROR;
        }

        kv->value.data = p;

        p = ngx_cpymem(p, value[2].data, value[2].len);

        for (i = 3; i <= last; i++) {
            p = ngx_cpymem(p, separator.data, separator.len);
            p = ngx_cpymem(p, value[i].data, value[i].len);
        }
    }

    return NGX_CONF_OK;
}


static int
ngx_stream_lua_get_init_configs(lua_State *L)
{
    ngx_stream_lua_config_main_conf_t  *lmcf;
    ngx_keyval_t                       *kv;
    ngx_uint_t                          i;

    lmcf = ngx_stream_cycle_get_module_main_conf(ngx_cycle,
                                                 ngx_stream_lua_config_module);

    if (lmcf != NULL && lmcf->keys != NULL) {
        i = lmcf->keys->nelts;

    } else {
        i = 0;
    }

    lua_createtable(L, 0, (int) i);

    if (lmcf == NULL || lmcf->keys == NULL) {
        return 1;
    }

    kv = lmcf->keys->elts;
    for (i = 0; i < lmcf->keys->nelts; i++) {
        lua_pushlstring(L, (char *) kv[i].key.data, kv[i].key.len);
        lua_pushlstring(L, (char *) kv[i].value.data, kv[i].value.len);
        lua_rawset(L, -3);
    }

    return 1;
}


static char *
ngx_stream_lua_config_directive(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_stream_lua_config_srv_conf_t *lscf = conf;

    ngx_str_t                         *value;
    u_char                            *p;
    ngx_stream_lua_config_keyval_t    *kv;
    ngx_stream_lua_config_cmd_t       *lcmd;
    ngx_uint_t                         i, last;
    ngx_str_t                          s, separator;

    ngx_stream_compile_complex_value_t   ccv;

    value = cf->args->elts;

    if (value[1].len == 0) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "lua config directive name cannot be empty");
        return NGX_CONF_ERROR;
    }

    for (p = value[1].data; p < value[1].data + value[1].len; p++) {
        if (!((*p >= '0' && *p <= '9')
              || (*p >= 'a' && *p <= 'z')
              || *p == '_'))
        {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid character in lua config "
                               "directive name \"%V\"", &value[1]);
            return NGX_CONF_ERROR;
        }
    }

    if (lscf->keys == NULL) {
        lscf->keys = ngx_array_create(cf->pool, 4,
                                      sizeof(ngx_stream_lua_config_keyval_t));
        if (lscf->keys == NULL) {
            return NGX_CONF_ERROR;
        }
    }

    kv = lscf->keys->elts;
    for (i = 0; i < lscf->keys->nelts; i++) {
        if (value[1].len == kv[i].key.len &&
            ngx_strncmp(value[1].data, kv[i].key.data, value[1].len) == 0)
        {
            break;
        }
    }

    if (i == lscf->keys->nelts) {
        kv = ngx_array_push(lscf->keys);
        if (kv == NULL) {
            return NGX_CONF_ERROR;
        }

        kv->key = value[1];

        kv->cmds = ngx_array_create(cf->pool, 4,
                                    sizeof(ngx_stream_lua_config_cmd_t));
        if (kv->cmds == NULL) {
            return NGX_CONF_ERROR;
        }

    } else {
        kv = &kv[i];
    }

    lcmd = ngx_array_push(kv->cmds);
    if (lcmd == NULL) {
        return NGX_CONF_ERROR;
    }

#if (NGX_CONDITION)
    lcmd->expr_id = ngx_condition_get_associated_expr_id(cf);
#else
    lcmd->negative = 0;
    lcmd->filter = NULL;
#endif

    last = cf->args->nelts - 1;

#if (NGX_CONDITION)
    if (ngx_strncmp(value[last].data, "if=", 3) == 0
        || ngx_strncmp(value[last].data, "if!=", 4) == 0)
    {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid parameter \"%V\"", &value[last]);
        return NGX_CONF_ERROR;
    }
#else
    if (ngx_strncmp(value[last].data, "if=", 3) == 0) {
        s.len = value[last].len - 3;
        s.data = value[last].data + 3;
        lcmd->negative = 0;

        ngx_memzero(&ccv, sizeof(ngx_stream_compile_complex_value_t));

        ccv.cf = cf;
        ccv.value = &s;
        ccv.complex_value = ngx_palloc(cf->pool,
                                       sizeof(ngx_stream_complex_value_t));
        if (ccv.complex_value == NULL) {
            return NGX_CONF_ERROR;
        }

        if (ngx_stream_compile_complex_value(&ccv) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        lcmd->filter = ccv.complex_value;
        last--;

    } else if (ngx_strncmp(value[last].data, "if!=", 4) == 0) {
        s.len = value[last].len - 4;
        s.data = value[last].data + 4;
        lcmd->negative = 1;

        ngx_memzero(&ccv, sizeof(ngx_stream_compile_complex_value_t));

        ccv.cf = cf;
        ccv.value = &s;
        ccv.complex_value = ngx_palloc(cf->pool,
                                       sizeof(ngx_stream_complex_value_t));
        if (ccv.complex_value == NULL) {
            return NGX_CONF_ERROR;
        }

        if (ngx_stream_compile_complex_value(&ccv) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        lcmd->filter = ccv.complex_value;
        last--;
    }
#endif

    separator.len = 1;

    if (last >= 3
        && ngx_strncmp(value[last].data, "separator=", 10) == 0)
    {
        if (value[last].len != 11) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid separator: \"%V\"",
                               &value[last]);
            return NGX_CONF_ERROR;
        }

        separator.data = value[last].data + 10;
        last--;

    } else {
        separator.data = (u_char *) ",";
    }

    if (last < 2) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "no value specified for lua_config \"%V\"",
                           &value[1]);
        return NGX_CONF_ERROR;
    }

    if (last == 2) {
        s = value[2];

    } else {
        s.len = separator.len * (last - 2);

        for (i = 2; i <= last; i++) {
            s.len += value[i].len;
        }

        p = ngx_pnalloc(cf->pool, s.len);
        if (p == NULL) {
            return NGX_CONF_ERROR;
        }

        s.data = p;

        p = ngx_cpymem(p, value[2].data, value[2].len);

        for (i = 3; i <= last; i++) {
            p = ngx_cpymem(p, separator.data, separator.len);
            p = ngx_cpymem(p, value[i].data, value[i].len);
        }
    }

    ngx_memzero(&ccv, sizeof(ngx_stream_compile_complex_value_t));

    ccv.cf = cf;
    ccv.value = &s;
    ccv.complex_value = ngx_palloc(cf->pool,
                                   sizeof(ngx_stream_complex_value_t));
    if (ccv.complex_value == NULL) {
        return NGX_CONF_ERROR;
    }

    if (ngx_stream_compile_complex_value(&ccv) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    lcmd->value = ccv.complex_value;

    return NGX_CONF_OK;
}


static void *
ngx_stream_lua_config_create_main_conf(ngx_conf_t *cf)
{
    ngx_stream_lua_config_main_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_stream_lua_config_main_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    /*
     * set by ngx_pcalloc():
     *
     *     conf->keys = NULL;
     */

    return conf;
}


static void *
ngx_stream_lua_config_create_srv_conf(ngx_conf_t *cf)
{
    ngx_stream_lua_config_srv_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_stream_lua_config_srv_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    /*
     * set by ngx_pcalloc():
     *
     *     conf->hash = { NULL };
     *     conf->keys = NULL;
     *     conf->upstream_hash = { NULL };
     *     conf->upstreams = NULL;
     */

    conf->hash_max_size = NGX_CONF_UNSET_UINT;
    conf->hash_bucket_size = NGX_CONF_UNSET_UINT;

    return conf;
}


static char *
ngx_stream_lua_config_merge_srv_conf(ngx_conf_t *cf, void *parent, void *child)
{
    ngx_stream_lua_config_srv_conf_t  *prev = parent;
    ngx_stream_lua_config_srv_conf_t  *conf = child;

    ngx_hash_init_t                    hash;
    ngx_hash_keys_arrays_t             ha;
    ngx_uint_t                         i, j, k, found;
    ngx_stream_lua_config_keyval_t    *src, *dst, *kv;
    ngx_stream_lua_config_cmd_t       *cmd_src, *cmd_dst;
    ngx_stream_lua_upstream_t         *us_src, *us_dst, *us;

    ngx_conf_merge_uint_value(conf->hash_max_size, prev->hash_max_size, 512);
    ngx_conf_merge_uint_value(conf->hash_bucket_size, prev->hash_bucket_size,
                              ngx_align(64, ngx_cacheline_size));

    /* merge keys and build conf->hash */

    if (prev->keys != NULL && prev->hash.buckets == NULL) {
        ngx_memzero(&ha, sizeof(ngx_hash_keys_arrays_t));
        ha.pool = cf->pool;
        ha.temp_pool = cf->temp_pool;

        if (ngx_hash_keys_array_init(&ha, NGX_HASH_SMALL) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        kv = prev->keys->elts;
        for (i = 0; i < prev->keys->nelts; i++) {
            if (ngx_hash_add_key(&ha, &kv[i].key, &kv[i], 0) != NGX_OK) {
                return NGX_CONF_ERROR;
            }
        }

        if (ha.keys.nelts > 0) {
            hash.key = ngx_hash_key;
            hash.max_size = (prev->hash_max_size != NGX_CONF_UNSET_UINT)
                            ? prev->hash_max_size : 512;
            hash.bucket_size = (prev->hash_bucket_size != NGX_CONF_UNSET_UINT)
                                ? prev->hash_bucket_size
                                : ngx_align(64, ngx_cacheline_size);
            hash.name = "lua_config_hash";
            hash.pool = cf->pool;
            hash.temp_pool = NULL;
            hash.hash = &prev->hash;

            if (ngx_hash_init(&hash, ha.keys.elts, ha.keys.nelts) != NGX_OK) {
                return NGX_CONF_ERROR;
            }
        }
    }

    if (conf->keys == NULL) {
        conf->hash = prev->hash;
        conf->keys = prev->keys;

    } else {

        if (prev->keys && prev->keys->nelts != 0) {
            src = prev->keys->elts;
            for (i = 0; i < prev->keys->nelts; i++) {
                found = 0;

                dst = conf->keys->elts;
                for (j = 0; j < conf->keys->nelts; j++) {
                    if (src[i].key.len == dst[j].key.len
                        && ngx_strcmp(dst[j].key.data, src[i].key.data) == 0)
                    {
                        found = 1;
                        break;
                    }
                }

                if (found) {
                    cmd_src = src[i].cmds->elts;
                    for (k = 0; k < src[i].cmds->nelts; k++) {
                        cmd_dst = ngx_array_push(dst[j].cmds);
                        if (cmd_dst == NULL) {
                            return NGX_CONF_ERROR;
                        }

                        *cmd_dst = cmd_src[k];
                    }

                    continue;
                }

                kv = ngx_array_push(conf->keys);
                if (kv == NULL) {
                    return NGX_CONF_ERROR;
                }

                *kv = src[i];
            }
        }

        ngx_memzero(&ha, sizeof(ngx_hash_keys_arrays_t));
        ha.pool = cf->pool;
        ha.temp_pool = cf->temp_pool;

        if (ngx_hash_keys_array_init(&ha, NGX_HASH_SMALL) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        kv = conf->keys->elts;
        for (i = 0; i < conf->keys->nelts; i++) {
            if (ngx_hash_add_key(&ha, &kv[i].key, &kv[i], 0) != NGX_OK) {
                return NGX_CONF_ERROR;
            }
        }

        if (ha.keys.nelts > 0) {
            hash.key = ngx_hash_key;
            hash.max_size = conf->hash_max_size;
            hash.bucket_size = conf->hash_bucket_size;
            hash.name = "lua_config_hash";
            hash.pool = cf->pool;
            hash.temp_pool = NULL;
            hash.hash = &conf->hash;

            if (ngx_hash_init(&hash, ha.keys.elts, ha.keys.nelts)
                != NGX_OK)
            {
                return NGX_CONF_ERROR;
            }
        }
    }

    /* merge upstreams and build conf->upstream_hash */

    if (prev->upstreams != NULL && prev->upstream_hash.buckets == NULL) {
        ngx_memzero(&ha, sizeof(ngx_hash_keys_arrays_t));
        ha.pool = cf->pool;
        ha.temp_pool = cf->temp_pool;

        if (ngx_hash_keys_array_init(&ha, NGX_HASH_SMALL) != NGX_OK) {
            return NGX_CONF_ERROR;
        }

        us = prev->upstreams->elts;
        for (i = 0; i < prev->upstreams->nelts; i++) {
            if (ngx_hash_add_key(&ha, &us[i].name, &us[i], 0) != NGX_OK) {
                return NGX_CONF_ERROR;
            }
        }

        if (ha.keys.nelts > 0) {
            hash.key = ngx_hash_key;
            hash.max_size = 512;
            hash.bucket_size = ngx_align(64, ngx_cacheline_size);
            hash.name = "lua_upstream_hash";
            hash.pool = cf->pool;
            hash.temp_pool = NULL;
            hash.hash = &prev->upstream_hash;

            if (ngx_hash_init(&hash, ha.keys.elts, ha.keys.nelts) != NGX_OK) {
                return NGX_CONF_ERROR;
            }
        }
    }

    if (conf->upstreams == NULL) {
        conf->upstream_hash = prev->upstream_hash;
        conf->upstreams = prev->upstreams;
        return NGX_CONF_OK;
    }

    if (prev->upstreams && prev->upstreams->nelts != 0) {
        us_src = prev->upstreams->elts;
        for (i = 0; i < prev->upstreams->nelts; i++) {
            found = 0;

            us_dst = conf->upstreams->elts;
            for (j = 0; j < conf->upstreams->nelts; j++) {
                if (us_src[i].name.len == us_dst[j].name.len
                    && ngx_strcmp(us_dst[j].name.data, us_src[i].name.data)
                       == 0)
                {
                    found = 1;
                    break;
                }
            }

            if (found) {
                continue;
            }

            us = ngx_array_push(conf->upstreams);
            if (us == NULL) {
                return NGX_CONF_ERROR;
            }

            *us = us_src[i];
        }
    }

    ngx_memzero(&ha, sizeof(ngx_hash_keys_arrays_t));
    ha.pool = cf->pool;
    ha.temp_pool = cf->temp_pool;

    if (ngx_hash_keys_array_init(&ha, NGX_HASH_SMALL) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    us = conf->upstreams->elts;
    for (i = 0; i < conf->upstreams->nelts; i++) {
        if (ngx_hash_add_key(&ha, &us[i].name, &us[i], 0) != NGX_OK) {
            return NGX_CONF_ERROR;
        }
    }

    if (ha.keys.nelts == 0) {
        return NGX_CONF_OK;
    }

    hash.key = ngx_hash_key;
    hash.max_size = 512;
    hash.bucket_size = ngx_align(64, ngx_cacheline_size);
    hash.name = "lua_upstream_hash";
    hash.pool = cf->pool;
    hash.temp_pool = NULL;
    hash.hash = &conf->upstream_hash;

    if (ngx_hash_init(&hash, ha.keys.elts, ha.keys.nelts) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}


static char *
ngx_stream_lua_upstream_block(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_stream_lua_config_srv_conf_t  *lscf = conf;

    ngx_str_t                        *value;
    ngx_stream_lua_upstream_t        *us;
    ngx_uint_t                        i;
    char                             *rv;
    ngx_conf_t                        save;

    value = cf->args->elts;

    if (value[1].len == 0) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "lua_upstream name cannot be empty");
        return NGX_CONF_ERROR;
    }

    if (lscf->upstreams == NULL) {
        lscf->upstreams = ngx_array_create(cf->pool, 4,
                                           sizeof(ngx_stream_lua_upstream_t));
        if (lscf->upstreams == NULL) {
            return NGX_CONF_ERROR;
        }
    }

    /* check for duplicate name in current context */
    us = lscf->upstreams->elts;
    for (i = 0; i < lscf->upstreams->nelts; i++) {
        if (value[1].len == us[i].name.len
            && ngx_strcmp(value[1].data, us[i].name.data) == 0)
        {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "duplicate lua_upstream \"%V\"", &value[1]);
            return NGX_CONF_ERROR;
        }
    }

    us = ngx_array_push(lscf->upstreams);
    if (us == NULL) {
        return NGX_CONF_ERROR;
    }

    us->name = value[1];

    us->servers = ngx_array_create(cf->pool, 4,
                                   sizeof(ngx_stream_lua_upstream_server_t));
    if (us->servers == NULL) {
        return NGX_CONF_ERROR;
    }

    us->keys = ngx_array_create(cf->pool, 4,
                                sizeof(ngx_stream_lua_config_keyval_t));
    if (us->keys == NULL) {
        return NGX_CONF_ERROR;
    }

    save = *cf;
    cf->handler = ngx_stream_lua_upstream;
    cf->handler_conf = conf;

    rv = ngx_conf_parse(cf, NULL);

    *cf = save;

    if (rv == NGX_CONF_OK && us->keys->nelts > 1) {
        ngx_qsort(us->keys->elts, us->keys->nelts,
                  sizeof(ngx_stream_lua_config_keyval_t),
                  ngx_stream_lua_upstream_key_cmp);
    }

    return rv;
}


static char *
ngx_stream_lua_upstream(ngx_conf_t *cf, ngx_command_t *dummy, void *conf)
{
    ngx_stream_lua_config_srv_conf_t   *lscf = conf;
    ngx_stream_lua_upstream_t          *us;
    ngx_str_t                          *value;
    ngx_uint_t                          i, last;
    ngx_stream_lua_upstream_server_t   *server;
    ngx_stream_lua_config_keyval_t     *kv;
    ngx_stream_lua_config_cmd_t        *lcmd;
    ngx_stream_compile_complex_value_t  ccv;
    ngx_str_t                           s, separator;
    ngx_url_t                           u;
    u_char                             *p;

    value = cf->args->elts;

    us = (ngx_stream_lua_upstream_t *) lscf->upstreams->elts
         + (lscf->upstreams->nelts - 1);
    if (us == NULL) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "lua_upstream handler called without context");
        return NGX_CONF_ERROR;
    }

    /* parse "server host[:port] [level=N] [weight=N] [down]" */
    if (ngx_strcmp(value[0].data, "server") == 0) {
        if (cf->args->nelts < 2) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid number of arguments in "
                               "\"server\" directive inside lua_upstream");
            return NGX_CONF_ERROR;
        }

        server = ngx_array_push(us->servers);
        if (server == NULL) {
            return NGX_CONF_ERROR;
        }

        server->level = 1;
        server->weight = 1;
        server->down = 0;
        server->port = 0;

        ngx_memzero(&u, sizeof(ngx_url_t));

        u.url = value[1];
        u.default_port = 0;
        u.no_resolve = 1;

        if (ngx_parse_url(cf->pool, &u) != NGX_OK) {
            if (u.err) {
                ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                   "%s in upstream \"%V\"", u.err, &u.url);
            }

            return NGX_CONF_ERROR;
        }

        if (u.family == AF_UNIX) {
            server->host.data = value[1].data;
            server->host.len = sizeof("unix:") - 1 + u.host.len;

        } else {
            server->host = u.host;
        }

        server->port = u.port;

        /* parse optional params: level=N, weight=N, down */
        for (i = 2; i < cf->args->nelts; i++) {
            if (ngx_strncmp(value[i].data, "level=", 6) == 0) {
                server->level = ngx_atoi(value[i].data + 6,
                                         value[i].len - 6);

                if (server->level == (ngx_uint_t) NGX_ERROR) {
                    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                       "invalid level value \"%V\"",
                                       &value[i]);
                    return NGX_CONF_ERROR;
                }

                continue;
            }

            if (ngx_strncmp(value[i].data, "weight=", 7) == 0) {
                server->weight = ngx_atoi(value[i].data + 7,
                                          value[i].len - 7);

                if (server->weight == (ngx_uint_t) NGX_ERROR) {
                    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                       "invalid weight value \"%V\"",
                                       &value[i]);
                    return NGX_CONF_ERROR;
                }

                if (server->weight == 0) {
                    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                                       "weight value cannot be zero "
                                       "\"%V\"", &value[i]);
                    return NGX_CONF_ERROR;
                }

                continue;
            }

            if (ngx_strcmp(value[i].data, "down") == 0) {
                server->down = 1;
                continue;
            }

            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid parameter \"%V\" in server directive "
                               "inside lua_upstream", &value[i]);

            return NGX_CONF_ERROR;
        }

        return NGX_CONF_OK;
    }

    /* parse other config items: key arg1 [arg2 ...] [separator=X] */
    if (cf->args->nelts < 2) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid number of the lua_upstream parameters");
        return NGX_CONF_ERROR;
    }

    /* validate key name */
    for (p = value[0].data; p < value[0].data + value[0].len; p++) {
        if (!((*p >= '0' && *p <= '9')
              || (*p >= 'a' && *p <= 'z')
              || *p == '_'))
        {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid character in lua_upstream "
                               "config key \"%V\"", &value[0]);
            return NGX_CONF_ERROR;
        }
    }

    if (ngx_strcmp(value[0].data, "name") == 0
        || ngx_strcmp(value[0].data, "crc32") == 0)
    {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "invalid directive name in lua_upstream");
        return NGX_CONF_ERROR;
    }

    /* find or create keyval */
    kv = us->keys->elts;
    for (i = 0; i < us->keys->nelts; i++) {
        if (value[0].len == kv[i].key.len
            && ngx_strncmp(value[0].data, kv[i].key.data, value[0].len) == 0)
        {
            break;
        }
    }

    if (i == us->keys->nelts) {
        kv = ngx_array_push(us->keys);
        if (kv == NULL) {
            return NGX_CONF_ERROR;
        }

        kv->key = value[0];

        kv->cmds = ngx_array_create(cf->pool, 4,
                                    sizeof(ngx_stream_lua_config_cmd_t));
        if (kv->cmds == NULL) {
            return NGX_CONF_ERROR;
        }

    } else {
        kv = &kv[i];
    }

    lcmd = ngx_array_push(kv->cmds);
    if (lcmd == NULL) {
        return NGX_CONF_ERROR;
    }

#if (NGX_CONDITION)
    lcmd->expr_id = NGX_CONDITION_NO_EXPR_ID;
#else
    lcmd->negative = 0;
    lcmd->filter = NULL;
#endif

    last = cf->args->nelts - 1;

    separator.len = 1;

    if (last >= 2
        && ngx_strncmp(value[last].data, "separator=", 10) == 0)
    {
        if (value[last].len != 11) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "invalid separator: \"%V\"",
                               &value[last]);
            return NGX_CONF_ERROR;
        }

        separator.data = value[last].data + 10;
        last--;

    } else {
        separator.data = (u_char *) ",";
    }

    if (last < 1) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "no value specified for lua_upstream "
                           "config key \"%V\"", &value[0]);
        return NGX_CONF_ERROR;
    }

    if (last == 1) {
        s = value[1];

    } else {
        s.len = last - 1;

        for (i = 1; i <= last; i++) {
            s.len += value[i].len;
        }

        p = ngx_pnalloc(cf->pool, s.len);
        if (p == NULL) {
            return NGX_CONF_ERROR;
        }

        s.data = p;

        p = ngx_cpymem(p, value[1].data, value[1].len);

        for (i = 2; i <= last; i++) {
            p = ngx_cpymem(p, separator.data, separator.len);
            p = ngx_cpymem(p, value[i].data, value[i].len);
        }
    }

    ngx_memzero(&ccv, sizeof(ngx_stream_compile_complex_value_t));

    ccv.cf = cf;
    ccv.value = &s;
    ccv.complex_value = ngx_palloc(cf->pool,
                                   sizeof(ngx_stream_complex_value_t));
    if (ccv.complex_value == NULL) {
        return NGX_CONF_ERROR;
    }

    if (ngx_stream_compile_complex_value(&ccv) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    lcmd->value = ccv.complex_value;

    return NGX_CONF_OK;
}


static ngx_int_t
ngx_stream_lua_config_get_value_internal(ngx_stream_session_t *s, u_char *name,
    size_t len, ngx_str_t *value)
{
    ngx_stream_lua_config_srv_conf_t  *lscf;
    ngx_stream_lua_config_keyval_t    *kv;
    ngx_stream_lua_config_cmd_t       *cmds;
    ngx_str_t                          val;
    ngx_uint_t                         key, i;

    if (s == NULL) {
        return NGX_DECLINED;
    }

    val.len = len;
    val.data = name;

    lscf = ngx_stream_get_module_srv_conf(s, ngx_stream_lua_config_module);

    if (lscf == NULL || lscf->keys == NULL || lscf->hash.buckets == NULL) {
        return NGX_DECLINED;
    }

    key = ngx_hash_key(val.data, val.len);

    kv = ngx_hash_find(&lscf->hash, key, val.data, val.len);
    if (kv == NULL) {
        return NGX_DECLINED;
    }

    cmds = kv->cmds->elts;
    for (i = 0; i < kv->cmds->nelts; i++) {
#if (NGX_CONDITION)
        if (ngx_stream_condition_get_expr_result(s, cmds[i].expr_id)
            != NGX_CONDITION_EXPR_HIT)
        {
            continue;
        }
#else
        if (cmds[i].filter) {
            if (ngx_stream_complex_value(s, cmds[i].filter, &val)
                != NGX_OK)
            {
                return NGX_ERROR;
            }

            if (val.len == 0
                || (val.len == 1 && val.data[0] == '0'))
            {
                if (!cmds[i].negative) {
                    continue;
                }

            } else {
                if (cmds[i].negative) {
                    continue;
                }
            }
        }
#endif

        if (ngx_stream_complex_value(s, cmds[i].value, value) != NGX_OK) {
            return NGX_ERROR;
        }

        return NGX_OK;
    }

    return NGX_DECLINED;
}


static int
ngx_stream_lua_config_get_config(lua_State *L)
{
    ngx_stream_session_t       *s;
    ngx_stream_lua_request_t   *r;
    u_char                     *name_data;
    size_t                      name_len;
    ngx_str_t                   value;
    ngx_int_t                   rc;

    if (lua_gettop(L) != 1) {
        return luaL_error(L, "exactly one argument expected");
    }

    name_data = (u_char *) luaL_checklstring(L, 1, &name_len);

    r = ngx_stream_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        return 1;
    }

    s = r->session;
    if (s == NULL) {
        lua_pushnil(L);
        return 1;
    }

    rc = ngx_stream_lua_config_get_value_internal(s, name_data, name_len,
                                                  &value);
    if (rc == NGX_OK) {
        lua_pushlstring(L, (char *) value.data, value.len);

    } else {
        lua_pushnil(L);
    }

    return 1;
}


static int
ngx_stream_lua_upstream_key_cmp(const void *a, const void *b)
{
    const ngx_stream_lua_config_keyval_t  *ka = a;
    const ngx_stream_lua_config_keyval_t  *kb = b;

    ngx_uint_t  min_len;
    ngx_int_t   rc;

    min_len = ngx_min(ka->key.len, kb->key.len);
    rc = ngx_strncmp(ka->key.data, kb->key.data, min_len);
    if (rc != 0) {
        return rc;
    }

    return (int) ka->key.len - (int) kb->key.len;
}


int
ngx_stream_lua_config_ffi_get(ngx_stream_lua_request_t *r,
    const u_char *name, size_t name_len, u_char **value, size_t *value_len,
    char **err)
{
    ngx_str_t  val;
    ngx_int_t  rc;

    if (value == NULL || value_len == NULL) {
        if (err != NULL) {
            *err = "invalid output buffer";
        }

        return NGX_ERROR;
    }

    if (r == NULL || r->session == NULL) {
        return NGX_DECLINED;
    }

    rc = ngx_stream_lua_config_get_value_internal(r->session,
                                                   (u_char *) name, name_len,
                                                   &val);
    if (rc == NGX_OK) {
        *value = val.data;
        *value_len = val.len;

    } else if (rc == NGX_ERROR && err != NULL) {
        *err = "failed to evaluate value";
    }

    return (int) rc;
}


int
ngx_stream_lua_config_ffi_get_init_configs(
    ngx_lua_config_ffi_keyval_t *configs, size_t *config_count, char **err)
{
    ngx_stream_lua_config_main_conf_t  *lmcf;
    ngx_keyval_t                       *kv;
    size_t                              capacity, required;
    ngx_uint_t                          i;

    if (config_count == NULL) {
        if (err != NULL) {
            *err = "config count is required";
        }

        return NGX_ERROR;
    }

    lmcf = ngx_stream_cycle_get_module_main_conf(ngx_cycle,
                                                 ngx_stream_lua_config_module);

    required = (lmcf != NULL && lmcf->keys != NULL)
               ? lmcf->keys->nelts : 0;
    capacity = *config_count;
    *config_count = required;

    if (configs == NULL) {
        return NGX_OK;
    }

    if (capacity < required) {
        if (err != NULL) {
            *err = "config buffer is too small";
        }

        return NGX_AGAIN;
    }

    if (required == 0) {
        return NGX_OK;
    }

    kv = lmcf->keys->elts;
    for (i = 0; i < required; i++) {
        configs[i].key = kv[i].key;
        configs[i].value = kv[i].value;
    }

    return NGX_OK;
}


int
ngx_stream_lua_config_ffi_get_upstream(ngx_stream_lua_request_t *r,
    const u_char *name, size_t name_len,
    ngx_lua_config_ffi_server_t *servers, size_t *server_count,
    ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
    u_char *crc32, size_t crc32_len, char **err)
{
    ngx_stream_session_t              *s;
    ngx_stream_lua_config_srv_conf_t  *lscf;
    ngx_stream_lua_upstream_t         *us;
    ngx_stream_lua_upstream_server_t  *us_servers;
    ngx_stream_lua_config_keyval_t    *kv;
    ngx_stream_lua_config_cmd_t       *cmds;
    ngx_str_t                          val;
    ngx_uint_t                         key, i;
    size_t                             server_capacity, config_capacity;
    size_t                             required_servers, required_configs;
    uint32_t                           crc;
    u_char                             num_buf[NGX_INT_T_LEN];
    size_t                             num_len;

    if (server_count == NULL || config_count == NULL) {
        if (err != NULL) {
            *err = "server and config counts are required";
        }

        return NGX_ERROR;
    }

    if (r == NULL || r->session == NULL) {
        return NGX_DECLINED;
    }

    s = r->session;
    lscf = ngx_stream_get_module_srv_conf(s, ngx_stream_lua_config_module);
    if (lscf == NULL || lscf->upstreams == NULL
        || lscf->upstream_hash.buckets == NULL)
    {
        return NGX_DECLINED;
    }

    key = ngx_hash_key((u_char *) name, name_len);
    us = ngx_hash_find(&lscf->upstream_hash, key, (u_char *) name, name_len);
    if (us == NULL) {
        return NGX_DECLINED;
    }

    required_servers = us->servers->nelts;
    required_configs = us->keys->nelts;
    server_capacity = *server_count;
    config_capacity = *config_count;
    *server_count = required_servers;
    *config_count = required_configs;

    if (servers == NULL && configs == NULL && crc32 == NULL) {
        return NGX_OK;
    }

    if ((required_servers != 0
         && (servers == NULL || server_capacity < required_servers))
        || (required_configs != 0
            && (configs == NULL || config_capacity < required_configs)))
    {
        if (err != NULL) {
            *err = "upstream output buffer is too small";
        }

        return NGX_AGAIN;
    }

    if (crc32 == NULL || crc32_len < 8) {
        if (err != NULL) {
            *err = "crc32 buffer is too small";
        }

        return NGX_AGAIN;
    }

    ngx_crc32_init(crc);
    ngx_crc32_update(&crc, us->name.data, us->name.len);

    us_servers = us->servers->elts;
    for (i = 0; i < required_servers; i++) {
        servers[i].host = us_servers[i].host;
        servers[i].port = us_servers[i].port;
        servers[i].level = us_servers[i].level;
        servers[i].weight = us_servers[i].weight;
        servers[i].down = us_servers[i].down;

        ngx_crc32_update(&crc, (u_char *) "|", 1);
        ngx_crc32_update(&crc, us_servers[i].host.data,
                         us_servers[i].host.len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", us_servers[i].port) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", us_servers[i].level) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", us_servers[i].weight) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        ngx_crc32_update(&crc, us_servers[i].down
                               ? (u_char *) "1" : (u_char *) "0", 1);
    }

    kv = us->keys->elts;
    for (i = 0; i < required_configs; i++) {
        cmds = kv[i].cmds->elts;

        if (ngx_stream_complex_value(s, cmds[0].value, &val) != NGX_OK) {
            if (err != NULL) {
                *err = "failed to evaluate upstream value";
            }

            return NGX_ERROR;
        }

        configs[i].key = kv[i].key;
        configs[i].value = val;

        ngx_crc32_update(&crc, (u_char *) "|", 1);
        ngx_crc32_update(&crc, kv[i].key.data, kv[i].key.len);
        ngx_crc32_update(&crc, (u_char *) "=", 1);
        ngx_crc32_update(&crc, val.data, val.len);
    }

    ngx_crc32_final(crc);
    (void) ngx_sprintf(crc32, "%08xD", crc);

    return NGX_OK;
}


static int
ngx_stream_lua_config_get_upstream(lua_State *L)
{
    ngx_stream_lua_request_t          *r;
    ngx_stream_session_t              *s;
    ngx_stream_lua_config_srv_conf_t  *lscf;
    ngx_stream_lua_upstream_t         *us;
    ngx_stream_lua_upstream_server_t  *servers;
    ngx_stream_lua_config_keyval_t    *kv, *sorted_kv;
    ngx_stream_lua_config_cmd_t       *cmds;
    ngx_str_t                          val;
    ngx_uint_t                         key, i;
    u_char                            *name_data;
    size_t                             name_len;
    uint32_t                           crc;
    u_char                             crc_str[8];
    size_t                             crc_str_len;

    u_char                             num_buf[NGX_INT_T_LEN];
    size_t                             num_len;

    if (lua_gettop(L) != 1) {
        return luaL_error(L, "exactly one argument expected");
    }

    name_data = (u_char *) luaL_checklstring(L, 1, &name_len);

    r = ngx_stream_lua_get_request(L);
    if (r == NULL) {
        lua_pushnil(L);
        return 1;
    }

    s = r->session;
    if (s == NULL) {
        lua_pushnil(L);
        return 1;
    }

    lscf = ngx_stream_get_module_srv_conf(s, ngx_stream_lua_config_module);
    if (lscf == NULL || lscf->upstreams == NULL
        || lscf->upstream_hash.buckets == NULL)
    {
        lua_pushnil(L);
        return 1;
    }

    key = ngx_hash_key(name_data, name_len);
    us = ngx_hash_find(&lscf->upstream_hash, key, name_data, name_len);
    if (us == NULL) {
        lua_pushnil(L);
        return 1;
    }

    /* incremental crc32 computation */
    ngx_crc32_init(crc);

    /* start with name */
    ngx_crc32_update(&crc, us->name.data, us->name.len);

    servers = us->servers->elts;

    /* create result table */
    lua_createtable(L, 0, 4 + us->keys->nelts);

    /* name */
    lua_pushlstring(L, (char *) us->name.data, us->name.len);
    lua_setfield(L, -2, "name");

    /* servers */
    lua_createtable(L, us->servers->nelts, 0);

    for (i = 0; i < us->servers->nelts; i++) {
        lua_createtable(L, 0, 5);

        lua_pushlstring(L, (char *) servers[i].host.data, servers[i].host.len);
        lua_setfield(L, -2, "host");

        lua_pushinteger(L, servers[i].port);
        lua_setfield(L, -2, "port");

        lua_pushinteger(L, servers[i].level);
        lua_setfield(L, -2, "level");

        lua_pushinteger(L, servers[i].weight);
        lua_setfield(L, -2, "weight");

        lua_pushboolean(L, servers[i].down);
        lua_setfield(L, -2, "down");

        lua_rawseti(L, -2, i + 1);

        /* crc: |host:port:level:weight:down */
        ngx_crc32_update(&crc, (u_char *) "|", 1);
        ngx_crc32_update(&crc, servers[i].host.data, servers[i].host.len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", servers[i].port) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", servers[i].level) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        num_len = ngx_sprintf(num_buf, "%ui", servers[i].weight) - num_buf;
        ngx_crc32_update(&crc, num_buf, num_len);
        ngx_crc32_update(&crc, (u_char *) ":", 1);
        if (servers[i].down) {
            ngx_crc32_update(&crc, (u_char *) "1", 1);

        } else {
            ngx_crc32_update(&crc, (u_char *) "0", 1);
        }
    }

    lua_setfield(L, -2, "servers");

    /* sort keys alphabetically for crc and output */
    kv = us->keys->elts;

    sorted_kv = ngx_palloc(s->connection->pool,
                           us->keys->nelts
                           * sizeof(ngx_stream_lua_config_keyval_t));
    if (sorted_kv == NULL) {
        return luaL_error(L, "memory allocation failed");
    }

    ngx_memcpy(sorted_kv, kv,
               us->keys->nelts * sizeof(ngx_stream_lua_config_keyval_t));

    ngx_qsort(sorted_kv, us->keys->nelts,
              sizeof(ngx_stream_lua_config_keyval_t),
              ngx_stream_lua_upstream_key_cmp);

    /* process config keys */
    for (i = 0; i < us->keys->nelts; i++) {
        cmds = sorted_kv[i].cmds->elts;

        if (ngx_stream_complex_value(s, cmds[0].value, &val) != NGX_OK) {
            return luaL_error(L, "failed to evaluate value");
        }

        lua_pushlstring(L, (char *) val.data, val.len);

        /* crc: |key=value */
        ngx_crc32_update(&crc, (u_char *) "|", 1);
        ngx_crc32_update(&crc, sorted_kv[i].key.data,
                         sorted_kv[i].key.len);
        ngx_crc32_update(&crc, (u_char *) "=", 1);
        ngx_crc32_update(&crc, val.data, val.len);

        lua_setfield(L, -2, (char *) sorted_kv[i].key.data);
    }

    /* compute crc32 */
    ngx_crc32_final(crc);
    crc_str_len = ngx_sprintf(crc_str, "%08xD", crc) - crc_str;

    lua_pushlstring(L, (char *) crc_str, crc_str_len);
    lua_setfield(L, -2, "crc32");

    return 1;
}


static int
ngx_stream_lua_config_create_module(lua_State *L)
{
    /* ngx.lua_config */

    lua_createtable(L, 0, 3);

    lua_pushcfunction(L, ngx_stream_lua_config_get_config);
    lua_setfield(L, -2, "get");

    lua_pushcfunction(L, ngx_stream_lua_config_get_upstream);
    lua_setfield(L, -2, "get_upstream");

    lua_pushcfunction(L, ngx_stream_lua_get_init_configs);
    lua_setfield(L, -2, "get_init_configs");

    return 1;
}
