
/*
 * Copyright (C) Hanada
 */


#include "ngx_lua_config_parse.h"


/* Largest integer for which adjacent integers remain distinct in Lua. */
#define NGX_LUA_CONFIG_MAX_INT  INT64_C(9007199254740991)


ngx_int_t
ngx_lua_config_parse_int(ngx_str_t *value, int64_t *result)
{
    u_char      *p;
    size_t       n;
    int64_t      v;
    ngx_uint_t   digit, negative;

    p = value->data;
    n = value->len;
    negative = n && *p == '-';

    if (negative) {
        p++;
        n--;
    }

    if (n == 0) {
        return NGX_ERROR;
    }

    v = 0;

    while (n--) {
        if (*p < '0' || *p > '9') {
            return NGX_ERROR;
        }

        digit = *p++ - '0';

        if (v > NGX_LUA_CONFIG_MAX_INT / 10
            || (v == NGX_LUA_CONFIG_MAX_INT / 10
                && digit > NGX_LUA_CONFIG_MAX_INT % 10))
        {
            return NGX_ERROR;
        }

        v = v * 10 + digit;
    }

    *result = negative ? -v : v;

    return NGX_OK;
}


ngx_int_t
ngx_lua_config_parse_path(ngx_pool_t *pool, ngx_str_t *prefix, ngx_str_t *path)
{
    if (path->len == 0) {
        return NGX_OK;
    }

    if (ngx_strlchr(path->data, path->data + path->len, '\0') != NULL) {
        return NGX_ERROR;
    }

    return ngx_get_full_name(pool, prefix, path);
}


ngx_int_t
ngx_lua_config_parse_access(ngx_conf_t *cf, ngx_str_t *value, ngx_uint_t *mode)
{
    u_char         *p, *last, *start;
    u_char          text[3][sizeof("group:rw")];
    ngx_str_t       args[4];
    ngx_conf_t      conf;
    ngx_uint_t      n, access;
    ngx_array_t     tokens;
    ngx_command_t   cmd = ngx_null_command;

    if (value->len == 0) {
        return NGX_ERROR;
    }

    p = value->data;
    last = p + value->len;
    n = 1;

    while (p < last) {
        while (p < last && (*p == ' ' || *p == '\t')) { p++; }

        if (p == last) {
            break;
        }

        if (n == 4) {
            return NGX_ERROR;
        }

        start = p;

        while (p < last && *p != ' ' && *p != '\t') {
            if (*p++ == '\0') {
                return NGX_ERROR;
            }
        }

        args[n].len = p - start;
        if (args[n].len >= sizeof(text[0])) {
            return NGX_ERROR;
        }

        args[n].data = text[n - 1];
        ngx_memcpy(args[n].data, start, args[n].len);
        args[n].data[args[n].len] = '\0';
        n++;
    }

    if (n == 1) {
        return NGX_ERROR;
    }

    /* The native setter expects NUL-terminated arguments after argv[0]. */
    ngx_str_null(&args[0]);
    ngx_memzero(&tokens, sizeof(ngx_array_t));
    tokens.elts = args;
    tokens.nelts = n;
    conf = *cf;
    conf.args = &tokens;
    access = NGX_CONF_UNSET_UINT;

    if (ngx_conf_set_access_slot(&conf, &cmd, &access) != NGX_CONF_OK) {
        return NGX_ERROR;
    }

    *mode = access;

    return NGX_OK;
}
