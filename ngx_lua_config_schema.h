
/*
 * Copyright (C) Hanada
 */

#ifndef _NGX_LUA_CONFIG_SCHEMA_H_INCLUDED_
#define _NGX_LUA_CONFIG_SCHEMA_H_INCLUDED_

#include <ngx_config.h>
#include <ngx_core.h>

#define NGX_LUA_CONFIG_SCHEMA_CONF   0x00800000

#define NGX_LUA_CONFIG_TOP           1
#define NGX_LUA_CONFIG_SERVER        2
#define NGX_LUA_CONFIG_LOCATION      4
#define NGX_LUA_CONFIG_UPSTREAM      8

#define NGX_LUA_CONFIG_FIRST         0
#define NGX_LUA_CONFIG_ALL           1
#define NGX_LUA_CONFIG_MERGE_BEFORE  2
#define NGX_LUA_CONFIG_MERGE_AFTER   3

#define NGX_LUA_CONFIG_STRING        1
#define NGX_LUA_CONFIG_FLAG          2
#define NGX_LUA_CONFIG_INT           3
#define NGX_LUA_CONFIG_NUMBER        4
#define NGX_LUA_CONFIG_SIZE          5
#define NGX_LUA_CONFIG_OFFSET        6
#define NGX_LUA_CONFIG_SEC           7
#define NGX_LUA_CONFIG_MSEC          8
#define NGX_LUA_CONFIG_PATH          9
#define NGX_LUA_CONFIG_ACCESS        10
#define NGX_LUA_CONFIG_ADDR          11
#define NGX_LUA_CONFIG_SWITCH        12

typedef struct {
    ngx_str_t          text;
    int64_t            integer;
    double             number;
    ngx_uint_t         port;
} ngx_lua_config_value_t;

typedef struct {
    ngx_str_t          name;
    ngx_uint_t         type;
    unsigned           option:1;
    unsigned           optional:1;
    unsigned           required:1;
    unsigned           rest:1;
    unsigned           complex:1;
    unsigned           has_default:1;
    unsigned           has_min:1;
    unsigned           has_max:1;
    ngx_str_t          fallback;
    ngx_str_t          min;
    ngx_str_t          max;
    ngx_array_t       *choices;
} ngx_lua_config_field_t;

typedef struct {
    ngx_str_t          name;
    ngx_array_t        fields;
    void              *layout;
} ngx_lua_config_shape_t;

typedef struct {
    ngx_str_t          name;
    ngx_str_t          source;
    ngx_uint_t         line;
    ngx_uint_t         contexts;
    ngx_uint_t         match;
    ngx_str_t          key;
    ngx_array_t        shapes;
    ngx_array_t       *defaults;
    void              *rule;
    unsigned           when:1;
    unsigned           nocase:1;
    unsigned           has_match:1;
    unsigned           has_when:1;
    unsigned           has_merge:1;
} ngx_lua_config_schema_t;

typedef struct {
    ngx_rbtree_t       ordinary;
    ngx_rbtree_t       upstream;
    ngx_rbtree_node_t  sentinel;
    ngx_str_t          file;
    ngx_uint_t         line;
    unsigned           stream:1;
    unsigned           frozen:1;
} ngx_lua_config_registry_t;

void ngx_lua_config_registry_init(ngx_lua_config_registry_t *reg,
    ngx_uint_t stream);
void ngx_lua_config_freeze(ngx_conf_t *cf, ngx_lua_config_registry_t *reg);
char *ngx_lua_config_declare(ngx_conf_t *cf, ngx_lua_config_registry_t *reg);
ngx_lua_config_schema_t *ngx_lua_config_schema_find(
    ngx_lua_config_registry_t *reg, ngx_str_t *name, ngx_uint_t upstream);
char *ngx_lua_config_schema_command(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf);
ngx_int_t ngx_lua_config_scalar(ngx_conf_t *cf, ngx_pool_t *pool,
    ngx_str_t *prefix, ngx_uint_t type, ngx_str_t *text,
    ngx_lua_config_value_t *out);
ngx_int_t ngx_lua_config_decimal_cmp(ngx_str_t *a, ngx_str_t *b);
ngx_int_t ngx_lua_config_validate(ngx_conf_t *cf, ngx_lua_config_field_t *f,
    ngx_str_t *text, ngx_lua_config_value_t *value);

#define ngx_lua_config_schema_entry(name, args)                              \
    { ngx_string(name), NGX_LUA_CONFIG_SCHEMA_CONF|args,                     \
      ngx_lua_config_schema_command, 0, 0, NULL }

#define ngx_lua_config_schema_commands                                       \
    ngx_lua_config_schema_entry("context", NGX_CONF_1MORE),                  \
    ngx_lua_config_schema_entry("variant", NGX_CONF_BLOCK|NGX_CONF_TAKE1),   \
    ngx_lua_config_schema_entry("argument", NGX_CONF_2MORE),                 \
    ngx_lua_config_schema_entry("option", NGX_CONF_1MORE),                   \
    ngx_lua_config_schema_entry("default", NGX_CONF_ANY),                    \
    ngx_lua_config_schema_entry("when", NGX_CONF_TAKE1),                     \
    ngx_lua_config_schema_entry("key", NGX_CONF_TAKE12),                     \
    ngx_lua_config_schema_entry("match", NGX_CONF_TAKE12)


static ngx_inline ngx_int_t
ngx_lua_config_equal(ngx_str_t *a, ngx_str_t *b)
{
    return a->len == b->len && ngx_strncmp(a->data, b->data, a->len) == 0;
}


#endif /* _NGX_LUA_CONFIG_SCHEMA_H_INCLUDED_ */
