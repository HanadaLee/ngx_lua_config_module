
/*
 * Copyright (C) Hanada
 */

#include <ngx_config.h>
#include <ngx_core.h>
#include "ngx_lua_config_record.h"


typedef struct {
    ngx_str_node_t             node;
    void                      *value;
} ngx_lua_config_index_node_t;

struct ngx_lua_config_chain_s {
    ngx_lua_config_record_t   *head;
    ngx_lua_config_record_t   *tail;
};

typedef struct {
    ngx_rbtree_node_t          node;
    ngx_lua_config_chain_t     records;
    ngx_lua_config_index_t    *keys;
} ngx_lua_config_bucket_t;

typedef struct {
    ngx_lua_config_main_t     *main;
    ngx_lua_config_scope_t    *scope;
} ngx_lua_config_group_parser_t;


static ngx_int_t
ngx_lua_config_copy(ngx_pool_t *pool, ngx_str_t *dst, ngx_str_t *src)
{
    dst->len = src->len;
    dst->data = ngx_pnalloc(pool, src->len + 1);
    if (dst->data == NULL) {
        return NGX_ERROR;
    }

    if (src->len) {
        ngx_memcpy(dst->data, src->data, src->len);
    }

    dst->data[src->len] = '\0';

    return NGX_OK;
}


void
ngx_lua_config_index_init(ngx_lua_config_index_t *index)
{
    ngx_rbtree_init(&index->names, &index->sentinel,
                    ngx_str_rbtree_insert_value);
}


void *
ngx_lua_config_index_find(ngx_lua_config_index_t *index, ngx_str_t *key)
{
    ngx_str_node_t  *node;

    if (index == NULL) {
        return NULL;
    }

    node = ngx_str_rbtree_lookup(&index->names, key,
                                 ngx_crc32_short(key->data, key->len));

    return node ? ((ngx_lua_config_index_node_t *) node)->value : NULL;
}


ngx_int_t
ngx_lua_config_index_add(ngx_pool_t *pool, ngx_lua_config_index_t *index,
    ngx_str_t *key, void *value)
{
    ngx_lua_config_index_node_t  *entry;

    entry = ngx_palloc(pool, sizeof(*entry));
    if (entry == NULL) {
        return NGX_ERROR;
    }

    if (ngx_lua_config_copy(pool, &entry->node.str, key) != NGX_OK) {
        return NGX_ERROR;
    }

    entry->node.node.key = ngx_crc32_short(key->data, key->len);
    entry->value = value;
    ngx_rbtree_insert(&index->names, &entry->node.node);

    return NGX_OK;
}


ngx_lua_config_main_t *
ngx_lua_config_main_create(ngx_conf_t *cf, ngx_uint_t stream,
    ngx_lua_config_compile_pt compile)
{
    ngx_lua_config_main_t  *main;

    main = ngx_pcalloc(cf->pool, sizeof(*main));
    if (main == NULL) {
        return NULL;
    }

    main->registry = ngx_pcalloc(cf->temp_pool, sizeof(*main->registry));
    if (main->registry == NULL) {
        return NULL;
    }

    ngx_lua_config_registry_init(main->registry, stream);
    ngx_lua_config_index_init(&main->names[0]);
    ngx_lua_config_index_init(&main->names[1]);
    main->seen = ngx_palloc(cf->temp_pool, sizeof(*main->seen));
    if (main->seen == NULL) {
        return NULL;
    }

    ngx_lua_config_index_init(main->seen);
    main->compile = compile;

    return main;
}


static ngx_lua_config_value_t *
ngx_lua_config_bound(ngx_conf_t *cf, ngx_uint_t type, ngx_str_t *text)
{
    ngx_lua_config_value_t  *bound;

    bound = ngx_palloc(cf->pool, sizeof(ngx_lua_config_value_t));
    if (bound == NULL) {
        return NULL;
    }

    if (ngx_lua_config_scalar(cf, cf->temp_pool, &cf->cycle->prefix, type,
                              text, bound) != NGX_OK)
    {
        return NULL;
    }

    ngx_str_null(&bound->text);

    if (type == NGX_LUA_CONFIG_NUMBER
        && ngx_lua_config_copy(cf->pool, &bound->text, text) != NGX_OK)
    {
        return NULL;
    }

    return bound;
}


static ngx_lua_config_layout_t *
ngx_lua_config_layout(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_shape_t *shape, ngx_lua_config_schema_t *schema)
{
    ngx_int_t                 rc;
    ngx_uint_t                i;
    ngx_lua_config_slot_t    *slot;
    ngx_lua_config_field_t   *f;
    ngx_lua_config_layout_t  *layout;

    if (shape->layout != NULL) {
        return shape->layout;
    }

    layout = ngx_pcalloc(cf->pool, sizeof(*layout));
    if (layout == NULL) {
        return NULL;
    }

    shape->layout = layout;
    layout->prefix = &cf->cycle->prefix;
    layout->id = ++main->layouts;
    layout->key = NGX_CONF_UNSET_UINT;
    if (shape->name.len) {
        rc = ngx_lua_config_copy(cf->pool, &layout->variant, &shape->name);
        if (rc != NGX_OK) {
            return NULL;
        }
    }

    layout->nslots = shape->fields.nelts;
    if (layout->nslots == 0) {
        return layout;
    }

    slot = ngx_pcalloc(cf->pool, layout->nslots * sizeof(*slot));
    if (slot == NULL) {
        return NULL;
    }

    layout->slots = slot;
    f = shape->fields.elts;
    for (i = 0; i < layout->nslots; i++, slot++) {
        if (ngx_lua_config_copy(cf->pool, &slot->name, &f[i].name) != NGX_OK) {
            return NULL;
        }

        slot->type = f[i].type;
        slot->rest = f[i].rest;
        if (ngx_lua_config_equal(&schema->key, &f[i].name)) {
            layout->key = i;
        }

        if (!f[i].complex) {
            continue;
        }

        if (f[i].has_min) {
            slot->min = ngx_lua_config_bound(cf, slot->type, &f[i].min);
            if (slot->min == NULL) {
                return NULL;
            }
        }

        if (f[i].has_max) {
            slot->max = ngx_lua_config_bound(cf, slot->type, &f[i].max);
            if (slot->max == NULL) {
                return NULL;
            }
        }
    }

    return layout;
}


static ngx_int_t
ngx_lua_config_item(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_field_t *field, ngx_str_t *text, ngx_uint_t constant,
    ngx_lua_config_item_t *item)
{
    ngx_str_t               input;
    ngx_lua_config_value_t  value;

    if (field->complex && text->len
        && ngx_strlchr(text->data, text->data + text->len, '$'))
    {
        if (constant || ngx_lua_config_copy(cf->pool, &input, text) != NGX_OK) {
            return NGX_ERROR;
        }

        item->script = main->compile(cf, &input);

        return item->script ? NGX_OK : NGX_ERROR;
    }

    if (ngx_lua_config_validate(cf, field, text, &value) != NGX_OK) {
        return NGX_ERROR;
    }

    item->value.integer = value.integer;
    item->value.number = value.number;
    item->value.port = value.port;
    if (field->type == NGX_LUA_CONFIG_STRING
        || field->type == NGX_LUA_CONFIG_PATH
        || field->type == NGX_LUA_CONFIG_ADDR)
    {
        return ngx_lua_config_copy(cf->pool, &item->value.text, &value.text);
    }

    return NGX_OK;
}


static ngx_lua_config_record_t *
ngx_lua_config_record(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_schema_t *schema, ngx_str_t *args, ngx_uint_t n,
    ngx_uint_t constant)
{
    u_char                   *eq, *buf;
    ngx_int_t                 rc;
    ngx_str_t                 text, name;
    ngx_uint_t                i, j, k, a, first, flag;
    ngx_lua_config_cell_t    *cell;
    ngx_lua_config_field_t   *f;
    ngx_lua_config_shape_t   *shape;
    ngx_lua_config_record_t  *r;

    a = 0;
    shape = schema->shapes.elts;
    if (shape->name.len) {
        for (i = 0; i < schema->shapes.nelts; i++) {
            if (n && ngx_lua_config_equal(&shape[i].name, &args[0])) {
                break;
            }
        }

        if (i == schema->shapes.nelts) {
            goto invalid;
        }

        shape += i;
        a++;
    }

    r = ngx_pcalloc(cf->pool, sizeof(*r));
    if (r == NULL) {
        return NULL;
    }

    r->layout = ngx_lua_config_layout(cf, main, shape, schema);
    if (r->layout == NULL) {
        return NULL;
    }

    if (shape->fields.nelts) {
        r->cells = ngx_pcalloc(cf->pool, shape->fields.nelts * sizeof(*cell));
        if (r->cells == NULL) {
            return NULL;
        }
    }

    f = shape->fields.elts;
    for (i = 0; i < shape->fields.nelts && !f[i].option; i++) {
        cell = &r->cells[i];
        if (a == n && !f[i].optional && !f[i].rest) {
            goto invalid;
        }

        cell->count = f[i].rest ? n - a : (a < n);
        if (cell->count == 0) {
            continue;
        }

        cell->items = ngx_pcalloc(cf->pool, cell->count * sizeof(*cell->items));
        if (cell->items == NULL) {
            return NULL;
        }

        for (j = 0; j < cell->count; j++) {
            rc = ngx_lua_config_item(cf, main, &f[i], &args[a++], constant,
                                     &cell->items[j]);
            if (rc != NGX_OK) {
                goto bad_field;
            }
        }
    }

    first = i;
    for (/* void */; a < n; a++) {
        text = args[a];
        eq = ngx_strlchr(text.data, text.data + text.len, '=');
        name.data = text.data;
        name.len = eq ? (size_t) (eq - text.data) : text.len;

        for (i = first; i < shape->fields.nelts; i++) {
            if (ngx_lua_config_equal(&f[i].name, &name)) {
                break;
            }
        }

        if (i == shape->fields.nelts) {
            goto invalid;
        }

        cell = &r->cells[i];
        flag = (f[i].type == NGX_LUA_CONFIG_SWITCH);
        if (cell->count || (eq == NULL) != flag) {
            goto bad_field;
        }

        cell->count = 1;
        cell->items = ngx_pcalloc(cf->pool, sizeof(*cell->items));
        if (cell->items == NULL) {
            return NULL;
        }

        if (eq == NULL) {
            cell->items->value.integer = 1;
        } else {
            text.len -= name.len + 1;
            text.data = eq + 1;
            rc = ngx_lua_config_item(cf, main, &f[i], &text, constant,
                                     cell->items);
            if (rc != NGX_OK) {
                goto bad_field;
            }
        }
    }

    for (i = 0; i < shape->fields.nelts; i++) {
        cell = &r->cells[i];
        if (cell->count) {
            continue;
        }

        if (f[i].required) {
            goto bad_field;
        }

        if (f[i].has_default || f[i].type == NGX_LUA_CONFIG_SWITCH) {
            cell->count = 1;
            cell->items = ngx_pcalloc(cf->pool, sizeof(*cell->items));
            if (cell->items == NULL) {
                return NULL;
            }

            if (f[i].has_default) {
                rc = ngx_lua_config_item(cf, main, &f[i], &f[i].fallback, 1,
                                         cell->items);
                if (rc != NGX_OK) {
                    goto bad_field;
                }
            }
        }
    }

    k = r->layout->key;
    if (k != NGX_CONF_UNSET_UINT) {
        cell = &r->cells[k];
        if (f[k].type == NGX_LUA_CONFIG_INT) {
            buf = ngx_pnalloc(cf->pool, NGX_INT64_LEN);
            if (buf == NULL) {
                return NULL;
            }

            r->key.data = buf;
            r->key.len = ngx_sprintf(buf, "%L", cell->items->value.integer)
                         - buf;
        } else {
            r->key = cell->items->value.text;
            if (r->key.len == 0) {
                i = k;
                goto bad_field;
            }

            if (schema->nocase) {
                r->key.data = ngx_pnalloc(cf->pool, r->key.len);
                if (r->key.data == NULL) {
                    return NULL;
                }

                ngx_strlow(r->key.data, cell->items->value.text.data,
                           r->key.len);
            }
        }
    }

    return r;

bad_field:
    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0, "invalid field \"%V\" in \"%V\"",
                       &f[i].name, &schema->name);

    return NULL;

invalid:
    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0, "invalid arguments for \"%V\"",
                       &schema->name);

    return NULL;
}


char *
ngx_lua_config_schema_block(ngx_conf_t *cf, ngx_lua_config_main_t *main)
{
    char                     *rv;
    ngx_str_t                *v;
    ngx_uint_t                i, j;
    ngx_lua_config_rule_t    *rule;
    ngx_lua_config_field_t   *f;
    ngx_lua_config_shape_t   *shape;
    ngx_lua_config_schema_t  *schema;

    v = cf->args->elts;
    rv = ngx_lua_config_declare(cf, main->registry);
    if (rv != NGX_CONF_OK) {
        return rv;
    }

    schema = ngx_lua_config_schema_find(main->registry, &v[1], 0);
    if (schema == NULL || schema->rule != NULL) {
        schema = ngx_lua_config_schema_find(main->registry, &v[1], 1);
    }

    rule = ngx_pcalloc(cf->pool, sizeof(*rule));
    if (rule == NULL) {
        return NGX_CONF_ERROR;
    }

    schema->rule = rule;
    rule->main = main;
    rule->hash_name.data = ngx_pnalloc(cf->pool, NGX_INT_T_LEN);
    if (rule->hash_name.data == NULL) {
        return NGX_CONF_ERROR;
    }

    rule->hash_name.len = ngx_sprintf(rule->hash_name.data, "%ui",
                                      ++main->rules) - rule->hash_name.data;
    rule->hash_key = ngx_hash_key(rule->hash_name.data, rule->hash_name.len);
    rule->mode = schema->match;
    rule->nocase = schema->nocase;
    rule->fixed = !schema->when
                  && (schema->contexts & ~NGX_LUA_CONFIG_UPSTREAM)
                     == NGX_LUA_CONFIG_TOP;
    shape = schema->shapes.elts;
    for (i = 0; i < schema->shapes.nelts; i++) {
        f = shape[i].fields.elts;
        for (j = 0; j < shape[i].fields.nelts; j++) {
            if (f[j].complex) {
                rule->fixed = 0;
            }

            if (f[j].name.len == schema->key.len
                && ngx_strncmp(f[j].name.data, schema->key.data,
                               schema->key.len) == 0)
            {
                rule->key_type = f[j].type;
            }
        }
    }

    if (schema->defaults) {
        rule->fallback = ngx_lua_config_record(cf, main, schema,
                                               schema->defaults->elts,
                                               schema->defaults->nelts, 1);
        if (rule->fallback == NULL) {
            return NGX_CONF_ERROR;
        }
    }

    if (((schema->contexts & ~NGX_LUA_CONFIG_UPSTREAM)
         && ngx_lua_config_index_add(cf->pool, &main->names[0], &schema->name,
                                     rule) != NGX_OK)
        || ((schema->contexts & NGX_LUA_CONFIG_UPSTREAM)
            && ngx_lua_config_index_add(cf->pool, &main->names[1],
                                        &schema->name, rule) != NGX_OK))
    {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}

static ngx_lua_config_bucket_t *
ngx_lua_config_bucket(ngx_pool_t *pool, ngx_lua_config_scope_t *scope,
    ngx_lua_config_rule_t *rule)
{
    size_t                    size;
    ngx_rbtree_key_t          key;
    ngx_rbtree_node_t        *node, *sentinel;
    ngx_lua_config_bucket_t  *bucket;

    key = (uintptr_t) rule;
    if (scope->rules == NULL) {
        if (pool == NULL) {
            return NULL;
        }

        size = sizeof(ngx_rbtree_t) + sizeof(ngx_rbtree_node_t);
        scope->rules = ngx_palloc(pool, size);
        if (scope->rules == NULL) {
            return NULL;
        }

        sentinel = (ngx_rbtree_node_t *) (scope->rules + 1);
        ngx_rbtree_init(scope->rules, sentinel, ngx_rbtree_insert_value);
    }

    sentinel = scope->rules->sentinel;
    node = scope->rules->root;
    while (node != sentinel) {
        if (node->key == key) {
            return (ngx_lua_config_bucket_t *) node;
        }

        node = key < node->key ? node->left : node->right;
    }

    if (pool == NULL) {
        return NULL;
    }

    bucket = ngx_pcalloc(pool, sizeof(*bucket));
    if (bucket) {
        bucket->node.key = key;
        ngx_rbtree_insert(scope->rules, &bucket->node);
    }

    return bucket;
}


char *
ngx_lua_config_set(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope, ngx_uint_t context, ngx_uint_t condition,
    ngx_uint_t start)
{
    uintptr_t                 id[2];
    ngx_str_t                *v, key;
    ngx_lua_config_schema_t  *schema;
    ngx_lua_config_record_t  *r;
    ngx_lua_config_bucket_t  *bucket;
    ngx_lua_config_chain_t   *chain;

    ngx_lua_config_freeze(cf, main->registry);
    v = cf->args->elts;
    schema = ngx_lua_config_schema_find(main->registry, &v[start],
                                        context == NGX_LUA_CONFIG_UPSTREAM);
    if (schema == NULL
        && ngx_lua_config_schema_find(main->registry, &v[start],
                                      context != NGX_LUA_CONFIG_UPSTREAM)
           == NULL)
    {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "unknown Lua directive \"%V\"", &v[start]);

        return NGX_CONF_ERROR;
    }

    if (schema == NULL || !(schema->contexts & context)
        || (!schema->when && condition != NGX_LUA_CONFIG_UNCONDITIONAL))
    {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "Lua directive \"%V\" is not allowed here",
                           &v[start]);

        return NGX_CONF_ERROR;
    }

    r = ngx_lua_config_record(cf, main, schema, &v[start + 1],
                              cf->args->nelts - start - 1, 0);
    if (r == NULL) {
        return NGX_CONF_ERROR;
    }

    r->condition = condition;
    bucket = ngx_lua_config_bucket(cf->pool, scope, schema->rule);
    if (bucket == NULL) {
        return NGX_CONF_ERROR;
    }

    chain = &bucket->records;
    if (schema->key.len) {
        if (bucket->keys == NULL) {
            bucket->keys = ngx_palloc(cf->pool, sizeof(*bucket->keys));
            if (bucket->keys == NULL) {
                return NGX_CONF_ERROR;
            }

            ngx_lua_config_index_init(bucket->keys);
        }

        chain = ngx_lua_config_index_find(bucket->keys, &r->key);
        if (chain == NULL) {
            chain = ngx_pcalloc(cf->pool, sizeof(*chain));
            if (chain == NULL
                || ngx_lua_config_index_add(cf->pool, bucket->keys, &r->key,
                                            chain) != NGX_OK)
            {
                return NGX_CONF_ERROR;
            }
        }
    }

    if (schema->match == NGX_LUA_CONFIG_FIRST) {
        if (chain->tail
            && chain->tail->condition == NGX_LUA_CONFIG_UNCONDITIONAL)
        {
            return "duplicate or unreachable record after unconditional entry";
        }

        if (condition != NGX_LUA_CONFIG_UNCONDITIONAL) {
            id[0] = (uintptr_t) chain;
            id[1] = condition;
            key.data = (u_char *) id;
            key.len = sizeof(id);
            if (ngx_lua_config_index_find(main->seen, &key)) {
                return "duplicate condition for key";
            }

            if (ngx_lua_config_index_add(cf->temp_pool, main->seen, &key, chain)
                != NGX_OK)
            {
                return NGX_CONF_ERROR;
            }
        }
    }

    if (chain != &bucket->records) {
        if (chain->tail) {
            chain->tail->next_key = r;
        } else {
            chain->head = r;
        }

        chain->tail = r;
    }

    if (bucket->records.tail) {
        bucket->records.tail->next = r;
    } else {
        bucket->records.head = r;
    }

    bucket->records.tail = r;

    return NGX_CONF_OK;
}


static char *
ngx_lua_config_group_directive(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    ngx_lua_config_group_parser_t  *p = conf;

    return ngx_lua_config_set(cf, p->main, p->scope, NGX_LUA_CONFIG_UPSTREAM,
                              NGX_LUA_CONFIG_UNCONDITIONAL, 0);
}


char *
ngx_lua_config_group_block(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope)
{
    ngx_str_t                      *v;
    ngx_conf_t                      gcf;
    ngx_lua_config_group_parser_t   p;

    ngx_lua_config_freeze(cf, main->registry);
    v = cf->args->elts;
    if (v[1].len == 0) {
        return "empty upstream name";
    }

    if (scope->groups == NULL) {
        scope->groups = ngx_palloc(cf->pool, sizeof(*scope->groups));
        if (scope->groups == NULL) {
            return NGX_CONF_ERROR;
        }

        ngx_lua_config_index_init(scope->groups);
    }

    if (ngx_lua_config_index_find(scope->groups, &v[1])) {
        return "duplicate upstream group";
    }

    p.main = main;
    p.scope = ngx_pcalloc(cf->pool, sizeof(*p.scope));
    if (p.scope == NULL || ngx_lua_config_index_add(cf->pool, scope->groups,
                                                    &v[1], p.scope) != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    gcf = *cf;
    gcf.handler = ngx_lua_config_group_directive;
    gcf.handler_conf = &p;

    return ngx_conf_parse(&gcf, NULL);
}


ngx_lua_config_scope_t *
ngx_lua_config_group_find(ngx_lua_config_scope_t *scope, ngx_str_t *name)
{
    ngx_lua_config_scope_t  *group;

    for (/* void */; scope; scope = scope->parent) {
        group = ngx_lua_config_index_find(scope->groups, name);
        if (group) {
            return group;
        }
    }

    return NULL;
}


static ngx_lua_config_record_t *
ngx_lua_config_level(ngx_lua_config_scope_t *scope, ngx_lua_config_rule_t *rule,
    ngx_str_t *key)
{
    ngx_lua_config_chain_t   *chain;
    ngx_lua_config_bucket_t  *bucket;

    if (scope->hash.buckets != NULL) {
        bucket = ngx_hash_find(&scope->hash, rule->hash_key,
                               rule->hash_name.data, rule->hash_name.len);
    } else {
        bucket = ngx_lua_config_bucket(NULL, scope, rule);
    }

    if (bucket == NULL || key == NULL) {
        return bucket ? bucket->records.head : NULL;
    }

    chain = ngx_lua_config_index_find(bucket->keys, key);

    return chain ? chain->head : NULL;
}


ngx_lua_config_record_t *
ngx_lua_config_ffi_level(ngx_lua_config_scope_t *scope,
    ngx_lua_config_rule_t *rule, u_char *data, size_t len)
{
    ngx_str_t  key;

    key.data = data;
    key.len = len;

    return ngx_lua_config_level(scope, rule, data ? &key : NULL);
}


ngx_int_t
ngx_lua_config_first(ngx_lua_config_scope_t *scope, ngx_lua_config_rule_t *rule,
    ngx_str_t *key, void *request, ngx_lua_config_match_pt match,
    ngx_lua_config_record_t **record)
{
    ngx_int_t                 rc;
    ngx_lua_config_record_t  *r;

    for (/* void */; scope; scope = scope->parent) {
        r = ngx_lua_config_level(scope, rule, key);
        rc = ngx_lua_config_next(r, key != NULL, request, match, record);
        if (rc != NGX_DECLINED) {
            return rc;
        }
    }

    *record = rule->fallback;

    return *record ? NGX_OK : NGX_DECLINED;
}


ngx_int_t
ngx_lua_config_next(ngx_lua_config_record_t *r, ngx_uint_t keyed, void *request,
    ngx_lua_config_match_pt match, ngx_lua_config_record_t **record)
{
    ngx_int_t  rc;

    for (/* void */; r; r = keyed ? r->next_key : r->next) {
        if (r->condition != NGX_LUA_CONFIG_UNCONDITIONAL) {
            rc = match(request, r->condition);
            if (rc == NGX_ERROR) {
                return NGX_ERROR;
            }

            if (rc == 0) {
                continue;
            }
        }

        *record = r;
        return NGX_OK;
    }

    return NGX_DECLINED;
}


static ngx_int_t
ngx_lua_config_bound_cmp(ngx_lua_config_slot_t *slot,
    ngx_lua_config_value_t *value, ngx_lua_config_value_t *bound)
{
    if (slot->type == NGX_LUA_CONFIG_NUMBER) {
        return ngx_lua_config_decimal_cmp(&value->text, &bound->text);
    }

    return (value->integer > bound->integer)
           - (value->integer < bound->integer);
}


ngx_int_t
ngx_lua_config_read(void *request, ngx_pool_t *pool, ngx_str_t *prefix,
    ngx_lua_config_eval_pt eval, ngx_lua_config_record_t *record,
    ngx_uint_t index, size_t item, ngx_lua_config_value_t *out)
{
    ngx_str_t                text;
    ngx_lua_config_slot_t   *slot;
    ngx_lua_config_cell_t   *cell;
    ngx_lua_config_item_t   *v;

    if (index >= record->layout->nslots) {
        return NGX_ERROR;
    }

    cell = &record->cells[index];
    if (item >= cell->count) {
        return NGX_DECLINED;
    }

    v = &cell->items[item];
    if (v->script == NULL) {
        *out = v->value;

        return NGX_OK;
    }

    slot = &record->layout->slots[index];
    if (request == NULL || eval(request, v->script, &text) != NGX_OK
        || ngx_lua_config_scalar(NULL, pool, prefix, slot->type, &text, out)
           != NGX_OK)
    {
        return NGX_ERROR;
    }

    if ((slot->min && ngx_lua_config_bound_cmp(slot, out, slot->min) < 0)
        || (slot->max && ngx_lua_config_bound_cmp(slot, out, slot->max) > 0))
    {
        return NGX_ERROR;
    }

    return NGX_OK;
}


char *
ngx_lua_config_init_main(ngx_conf_t *cf, ngx_lua_config_main_t *main,
    ngx_lua_config_scope_t *scope)
{
    main->registry = NULL;
    main->seen = NULL;
    main->top = scope;

    return ngx_lua_config_scope_init(cf, scope, NULL);
}


ngx_lua_config_scope_t *
ngx_lua_config_create_scope(ngx_conf_t *cf)
{
    ngx_lua_config_scope_t  *scope;

    scope = ngx_pcalloc(cf->pool, sizeof(ngx_lua_config_scope_t));
    if (scope == NULL) {
        return NULL;
    }

    scope->max_size = NGX_CONF_UNSET_UINT;
    scope->bucket_size = NGX_CONF_UNSET_UINT;

    return scope;
}


char *
ngx_lua_config_scope_init(ngx_conf_t *cf, ngx_lua_config_scope_t *scope,
    ngx_lua_config_scope_t *parent)
{
    ngx_uint_t                n, merge_before;
    ngx_array_t               keys;
    ngx_hash_key_t           *entry;
    ngx_hash_init_t           hash;
    ngx_rbtree_node_t        *node;
    ngx_lua_config_rule_t    *rule;
    ngx_lua_config_scope_t  **before;

    if (parent) {
        ngx_conf_merge_uint_value(scope->max_size, parent->max_size, 512);
        ngx_conf_merge_uint_value(scope->bucket_size, parent->bucket_size,
                                  ngx_cacheline_size);
        scope->parent = (parent->rules || parent->hash.buckets
                         || parent->groups) ? parent : parent->parent;
        scope->before = parent->before;

    } else {
        ngx_conf_init_uint_value(scope->max_size, 512);
        ngx_conf_init_uint_value(scope->bucket_size, ngx_cacheline_size);
    }

    if (scope->rules == NULL) {
        return NGX_CONF_OK;
    }

    if (ngx_array_init(&keys, cf->temp_pool, 4, sizeof(ngx_hash_key_t))
        != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    merge_before = 0;

    for (node = ngx_rbtree_min(scope->rules->root, scope->rules->sentinel);
         node; node = ngx_rbtree_next(scope->rules, node))
    {
        rule = (ngx_lua_config_rule_t *) (uintptr_t) node->key;
        entry = ngx_array_push(&keys);
        if (entry == NULL) {
            return NGX_CONF_ERROR;
        }

        entry->key = rule->hash_name;
        entry->key_hash = rule->hash_key;
        entry->value = node;

        if (rule->mode == NGX_LUA_CONFIG_MERGE_BEFORE) {
            merge_before = 1;
        }
    }

    if (merge_before) {
        before = scope->before;

        for (n = 0; before && before[n]; n++) { /* void */ }

        scope->before = ngx_palloc(cf->pool,
                                   (n + 2) * sizeof(ngx_lua_config_scope_t *));
        if (scope->before == NULL) {
            return NGX_CONF_ERROR;
        }

        if (n) {
            ngx_memcpy(scope->before, before,
                       n * sizeof(ngx_lua_config_scope_t *));
        }

        scope->before[n] = scope;
        scope->before[n + 1] = NULL;
    }

    ngx_memzero(&hash, sizeof(ngx_hash_init_t));
    hash.hash = &scope->hash;
    hash.key = ngx_hash_key;
    hash.max_size = scope->max_size;
    hash.bucket_size = ngx_align(scope->bucket_size, ngx_cacheline_size);
    hash.name = "lua_config_hash";
    hash.pool = cf->pool;
    hash.temp_pool = cf->temp_pool;
    if (ngx_hash_init(&hash, keys.elts, keys.nelts) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    scope->rules = NULL;

    return NGX_CONF_OK;
}


ngx_uint_t
ngx_lua_config_field_index(ngx_lua_config_layout_t *layout, u_char *name,
    size_t len, int *info)
{
    ngx_uint_t              i;
    ngx_lua_config_slot_t  *slot;

    slot = layout->slots;
    for (i = 0; i < layout->nslots; i++) {
        if (slot[i].name.len == len
            && ngx_strncmp(slot[i].name.data, name, len) == 0)
        {
            info[0] = slot[i].type;
            info[1] = slot[i].rest;

            return i;
        }
    }

    return NGX_CONF_UNSET_UINT;
}
