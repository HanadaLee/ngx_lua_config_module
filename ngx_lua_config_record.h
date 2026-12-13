
/*
 * Copyright (C) Hanada
 */

#ifndef _NGX_LUA_CONFIG_RECORD_H_INCLUDED_
#define _NGX_LUA_CONFIG_RECORD_H_INCLUDED_

#include "ngx_lua_config_schema.h"

#define NGX_LUA_CONFIG_UNCONDITIONAL  ((ngx_uint_t) -1)

typedef struct ngx_lua_config_main_s    ngx_lua_config_main_t;
typedef struct ngx_lua_config_record_s  ngx_lua_config_record_t;
typedef struct ngx_lua_config_scope_s   ngx_lua_config_scope_t;
typedef struct ngx_lua_config_rule_s    ngx_lua_config_rule_t;
typedef struct ngx_lua_config_chain_s   ngx_lua_config_chain_t;

typedef void *(*ngx_lua_config_compile_pt)(ngx_conf_t *cf, ngx_str_t *text);
typedef ngx_int_t (*ngx_lua_config_eval_pt)(void *request, void *script,
    ngx_str_t *out);
typedef ngx_int_t (*ngx_lua_config_match_pt)(void *request, ngx_uint_t id);

typedef struct {
    ngx_str_t                  name;
    ngx_uint_t                 type;
    unsigned                   rest:1;
    ngx_lua_config_value_t    *min;
    ngx_lua_config_value_t    *max;
} ngx_lua_config_slot_t;

typedef struct {
    ngx_uint_t                 id;
    ngx_str_t                  variant;
    ngx_lua_config_slot_t     *slots;
    ngx_str_t                 *prefix;
    ngx_uint_t                 nslots;
    ngx_uint_t                 key;
} ngx_lua_config_layout_t;

typedef struct {
    ngx_lua_config_value_t     value;
    void                      *script;
} ngx_lua_config_item_t;

typedef struct {
    ngx_lua_config_item_t     *items;
    size_t                     count;
} ngx_lua_config_cell_t;

struct ngx_lua_config_record_s {
    ngx_lua_config_layout_t   *layout;
    ngx_lua_config_cell_t     *cells;
    ngx_lua_config_record_t   *next;
    ngx_lua_config_record_t   *next_key;
    ngx_str_t                  key;
    ngx_uint_t                 condition;
};

struct ngx_lua_config_rule_s {
    ngx_lua_config_main_t     *main;
    ngx_str_t                  hash_name;
    ngx_uint_t                 hash_key;
    ngx_uint_t                 mode;
    ngx_uint_t                 key_type;
    ngx_uint_t                 nocase;
    ngx_uint_t                 fixed;
    ngx_lua_config_record_t   *fallback;
};

typedef struct {
    ngx_rbtree_t               names;
    ngx_rbtree_node_t          sentinel;
} ngx_lua_config_index_t;

struct ngx_lua_config_scope_s {
    ngx_lua_config_scope_t    *parent;
    ngx_lua_config_scope_t   **before;
    ngx_lua_config_index_t    *groups;
    ngx_rbtree_t              *rules;
    ngx_hash_t                 hash;
    ngx_uint_t                 max_size;
    ngx_uint_t                 bucket_size;
};

struct ngx_lua_config_main_s {
    ngx_lua_config_registry_t *registry;
    ngx_lua_config_index_t     names[2];
    ngx_lua_config_index_t    *seen;
    ngx_lua_config_scope_t    *top;
    ngx_uint_t                 rules;
    ngx_uint_t                 layouts;
    ngx_lua_config_compile_pt  compile;
};

ngx_uint_t ngx_lua_config_field_index(ngx_lua_config_layout_t *layout,
    u_char *name, size_t len, int *info);
void ngx_lua_config_index_init(ngx_lua_config_index_t *index);
void *ngx_lua_config_index_find(ngx_lua_config_index_t *index, ngx_str_t *key);
ngx_int_t ngx_lua_config_index_add(ngx_pool_t *pool,
    ngx_lua_config_index_t *index, ngx_str_t *key, void *value);
ngx_lua_config_main_t *ngx_lua_config_main_create(ngx_conf_t *cf,
    ngx_uint_t stream, ngx_lua_config_compile_pt compile);
char *ngx_lua_config_init_main(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope);
ngx_lua_config_scope_t *ngx_lua_config_create_scope(ngx_conf_t *cf);
char *ngx_lua_config_scope_init(ngx_conf_t *cf, ngx_lua_config_scope_t *scope,
    ngx_lua_config_scope_t *parent);
char *ngx_lua_config_schema_block(ngx_conf_t *cf, ngx_lua_config_main_t *main);
char *ngx_lua_config_set(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope, ngx_uint_t context, ngx_uint_t condition,
    ngx_uint_t start);
char *ngx_lua_config_group_block(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope);
ngx_lua_config_scope_t *ngx_lua_config_group_find(ngx_lua_config_scope_t *scope,
    ngx_str_t *name);
ngx_int_t ngx_lua_config_first(ngx_lua_config_scope_t *scope,
    ngx_lua_config_rule_t *rule, ngx_str_t *key, void *request,
    ngx_lua_config_match_pt match, ngx_lua_config_record_t **record);
ngx_int_t ngx_lua_config_next(ngx_lua_config_record_t *r, ngx_uint_t keyed,
    void *request, ngx_lua_config_match_pt match,
    ngx_lua_config_record_t **record);
ngx_lua_config_record_t *ngx_lua_config_ffi_level(ngx_lua_config_scope_t *scope,
    ngx_lua_config_rule_t *rule, u_char *data, size_t len);
ngx_int_t ngx_lua_config_read(void *request, ngx_pool_t *pool,
    ngx_str_t *prefix, ngx_lua_config_eval_pt eval,
    ngx_lua_config_record_t *record, ngx_uint_t slot, size_t item,
    ngx_lua_config_value_t *out);

#endif /* _NGX_LUA_CONFIG_RECORD_H_INCLUDED_ */
