
/*
 * Copyright (C) Hanada
 */


#ifndef _NGX_LUA_CONFIG_PARSE_H_INCLUDED_
#define _NGX_LUA_CONFIG_PARSE_H_INCLUDED_


#include <ngx_config.h>
#include <ngx_core.h>


ngx_int_t ngx_lua_config_parse_int(ngx_str_t *value, int64_t *result);
ngx_int_t ngx_lua_config_parse_path(ngx_pool_t *pool, ngx_str_t *prefix,
    ngx_str_t *path);
ngx_int_t ngx_lua_config_parse_access(ngx_conf_t *cf, ngx_str_t *value,
    ngx_uint_t *mode);


#endif /* _NGX_LUA_CONFIG_PARSE_H_INCLUDED_ */
