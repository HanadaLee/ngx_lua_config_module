
/*
 * Copyright (C) Hanada
 */

#include <ngx_config.h>
#include <ngx_core.h>
#include <float.h>
#include "ngx_lua_config_schema.h"
#include "ngx_lua_config_parse.h"


typedef struct {
    ngx_lua_config_registry_t  *registry;
    ngx_lua_config_schema_t    *schema;
    ngx_lua_config_shape_t     *shape;
} ngx_lua_config_parser_t;


typedef struct {
    ngx_str_node_t             node;
    ngx_lua_config_schema_t   *schema;
} ngx_lua_config_name_t;


typedef struct {
    ngx_str_t                  whole;
    ngx_str_t                  fraction;
    ngx_int_t                  sign;
} ngx_lua_config_decimal_t;


static ngx_str_t  ngx_lua_config_types[] = {
    ngx_null_string,
    ngx_string("string"),
    ngx_string("flag"),
    ngx_string("int"),
    ngx_string("number"),
    ngx_string("size"),
    ngx_string("offset"),
    ngx_string("sec"),
    ngx_string("msec"),
    ngx_string("path"),
    ngx_string("access"),
    ngx_string("addr")
};


#define ngx_lua_config_literal(s, literal)                                   \
    ((s)->len == sizeof(literal) - 1                                         \
     && ngx_strncmp((s)->data, literal, sizeof(literal) - 1) == 0)


static ngx_int_t
ngx_lua_config_decimal(ngx_str_t *s, ngx_lua_config_decimal_t *d)
{
    u_char  *p, *last;

    if (s->len == 0) {
        return NGX_ERROR;
    }

    p = s->data;
    last = p + s->len;
    d->sign = (*p == '-') ? -1 : 1;
    if (*p == '-' || *p == '+') {
        p++;
    }

    if (p == last) {
        return NGX_ERROR;
    }

    while (p < last && *p == '0') { p++; }
    d->whole.data = p;
    while (p < last && *p >= '0' && *p <= '9') { p++; }
    d->whole.len = p - d->whole.data;
    ngx_str_null(&d->fraction);

    if (p < last) {
        if (*p++ != '.' || p == last) {
            return NGX_ERROR;
        }

        d->fraction.data = p;
        while (p < last && *p >= '0' && *p <= '9') { p++; }
        if (p != last) {
            return NGX_ERROR;
        }

        while (p > d->fraction.data && p[-1] == '0') { p--; }
        d->fraction.len = p - d->fraction.data;
    }

    if (d->whole.len == 0 && d->fraction.len == 0) {
        d->sign = 0;
    }

    return NGX_OK;
}


ngx_int_t
ngx_lua_config_decimal_cmp(ngx_str_t *a, ngx_str_t *b)
{
    size_t                    n;
    ngx_int_t                 rc;
    ngx_lua_config_decimal_t  x, y;

    /* Both inputs have already passed the decimal parser. */
    (void) ngx_lua_config_decimal(a, &x);
    (void) ngx_lua_config_decimal(b, &y);
    if (x.sign != y.sign) {
        return x.sign - y.sign;
    }

    if (x.whole.len != y.whole.len) {
        return x.whole.len < y.whole.len ? -x.sign : x.sign;
    }

    rc = ngx_memcmp(x.whole.data, y.whole.data, x.whole.len);
    if (rc == 0) {
        n = ngx_min(x.fraction.len, y.fraction.len);
        if (n) {
            rc = ngx_memcmp(x.fraction.data, y.fraction.data, n);
        }

        if (rc == 0 && x.fraction.len != y.fraction.len) {
            rc = x.fraction.len < y.fraction.len ? -1 : 1;
        }
    }

    return rc * x.sign;
}


ngx_int_t
ngx_lua_config_scalar(ngx_conf_t *cf, ngx_pool_t *pool, ngx_str_t *prefix,
    ngx_uint_t type, ngx_str_t *text, ngx_lua_config_value_t *out)
{
    char                       buf[64], *p, *end;
    ngx_url_t                  u;
    ngx_uint_t                 mode;
    ngx_lua_config_decimal_t   decimal;

    ngx_memzero(out, sizeof(*out));
    out->text = *text;
    switch (type) {
    case NGX_LUA_CONFIG_STRING:
        return NGX_OK;

    case NGX_LUA_CONFIG_FLAG:
        if (ngx_lua_config_literal(text, "on")) {
            out->integer = 1;

            return NGX_OK;
        }

        return ngx_lua_config_literal(text, "off") ? NGX_OK : NGX_ERROR;

    case NGX_LUA_CONFIG_INT:
        return ngx_lua_config_parse_int(text, &out->integer);

    case NGX_LUA_CONFIG_NUMBER:
        if (ngx_lua_config_decimal(text, &decimal) != NGX_OK) {
            return NGX_ERROR;
        }

        p = buf;
        if (text->len >= sizeof(buf)) {
            p = ngx_pnalloc(pool, text->len + 1);
            if (p == NULL) {
                return NGX_ERROR;
            }
        }

        ngx_memcpy(p, text->data, text->len);
        p[text->len] = '\0';
        out->number = strtod(p, &end);
        if (end != p + text->len || out->number > DBL_MAX
            || out->number < -DBL_MAX || (out->number == 0 && decimal.sign))
        {
            return NGX_ERROR;
        }

        return NGX_OK;

    case NGX_LUA_CONFIG_SIZE:
        out->integer = ngx_parse_size(text);
        break;
    case NGX_LUA_CONFIG_OFFSET:
        out->integer = ngx_parse_offset(text);
        break;
    case NGX_LUA_CONFIG_SEC:
    case NGX_LUA_CONFIG_MSEC:
        out->integer = ngx_parse_time(text, type == NGX_LUA_CONFIG_SEC);
        break;
    case NGX_LUA_CONFIG_PATH:
        return ngx_lua_config_parse_path(pool, prefix, &out->text);

    case NGX_LUA_CONFIG_ACCESS:
        if (cf == NULL || ngx_lua_config_parse_access(cf, text, &mode)
                          != NGX_OK)
        {
            return NGX_ERROR;
        }

        out->integer = mode;

        return NGX_OK;

    case NGX_LUA_CONFIG_ADDR:
        if (text->len == 0) {
            return NGX_ERROR;
        }

        ngx_memzero(&u, sizeof(ngx_url_t));
        u.url = *text;
        u.no_resolve = 1;
        if (ngx_parse_url(pool, &u) != NGX_OK) {
            return NGX_ERROR;
        }

        out->text = u.host;

#if (NGX_HAVE_UNIX_DOMAIN)
        if (u.family == AF_UNIX) {
            out->text.data = text->data;
            out->text.len = sizeof("unix:") - 1 + u.host.len;
        }
#endif

        out->port = u.port;

        return NGX_OK;

    default:
        return NGX_ERROR;
    }

    return out->integer == NGX_ERROR ? NGX_ERROR : NGX_OK;
}


static ngx_int_t
ngx_lua_config_compare(ngx_conf_t *cf, ngx_lua_config_field_t *f,
    ngx_lua_config_value_t *value, ngx_str_t *text, ngx_int_t *cmp)
{
    ngx_lua_config_value_t  other;

    if (ngx_lua_config_scalar(cf, cf->temp_pool, &cf->cycle->prefix, f->type,
                              text, &other) != NGX_OK)
    {
        return NGX_ERROR;
    }

    if (f->type == NGX_LUA_CONFIG_NUMBER) {
        *cmp = ngx_lua_config_decimal_cmp(&value->text, text);
    } else if (f->type == NGX_LUA_CONFIG_STRING) {
        *cmp = !ngx_lua_config_equal(&value->text, text);
    } else {
        *cmp = (value->integer > other.integer)
               - (value->integer < other.integer);
    }

    return NGX_OK;
}


ngx_int_t
ngx_lua_config_validate(ngx_conf_t *cf, ngx_lua_config_field_t *f,
    ngx_str_t *text, ngx_lua_config_value_t *value)
{
    ngx_int_t               cmp;
    ngx_str_t              *choices;
    ngx_uint_t              i;

    if (ngx_lua_config_scalar(cf, cf->temp_pool, &cf->cycle->prefix, f->type,
                              text, value) != NGX_OK)
    {
        return NGX_ERROR;
    }

    if (f->has_min && (ngx_lua_config_compare(cf, f, value, &f->min, &cmp)
                       != NGX_OK || cmp < 0))
    {
        return NGX_ERROR;
    }

    if (f->has_max && (ngx_lua_config_compare(cf, f, value, &f->max, &cmp)
                       != NGX_OK || cmp > 0))
    {
        return NGX_ERROR;
    }

    if (f->choices != NULL) {
        choices = f->choices->elts;
        for (i = 0; i < f->choices->nelts; i++) {
            if (ngx_lua_config_compare(cf, f, value, &choices[i], &cmp)
                != NGX_OK)
            {
                return NGX_ERROR;
            }

            if (cmp == 0) {
                return NGX_OK;
            }
        }

        return NGX_ERROR;
    }

    return NGX_OK;
}


void
ngx_lua_config_registry_init(ngx_lua_config_registry_t *reg, ngx_uint_t stream)
{
    ngx_rbtree_init(&reg->ordinary, &reg->sentinel,
                    ngx_str_rbtree_insert_value);
    ngx_rbtree_init(&reg->upstream, &reg->sentinel,
                    ngx_str_rbtree_insert_value);
    reg->stream = stream;
}


void
ngx_lua_config_freeze(ngx_conf_t *cf, ngx_lua_config_registry_t *reg)
{
    if (!reg->frozen) {
        reg->frozen = 1;
        reg->file = cf->conf_file->file.name;
        reg->line = cf->conf_file->line;
    }
}


ngx_lua_config_schema_t *
ngx_lua_config_schema_find(ngx_lua_config_registry_t *reg, ngx_str_t *name,
    ngx_uint_t upstream)
{
    ngx_str_node_t  *node;

    node = ngx_str_rbtree_lookup(upstream ? &reg->upstream : &reg->ordinary,
                                 name, ngx_crc32_short(name->data, name->len));

    return node ? ((ngx_lua_config_name_t *) node)->schema : NULL;
}


static ngx_int_t
ngx_lua_config_register(ngx_conf_t *cf, ngx_rbtree_t *tree,
    ngx_lua_config_schema_t *schema)
{
    ngx_lua_config_name_t  *entry;

    entry = ngx_pcalloc(cf->temp_pool, sizeof(ngx_lua_config_name_t));
    if (entry == NULL) {
        return NGX_ERROR;
    }

    entry->node.str = schema->name;
    entry->node.node.key = ngx_crc32_short(schema->name.data, schema->name.len);
    entry->schema = schema;
    ngx_rbtree_insert(tree, &entry->node.node);

    return NGX_OK;
}

static ngx_int_t
ngx_lua_config_identifier(ngx_str_t *s)
{
    return s->len && ngx_strlchr(s->data, s->data + s->len, '$') == NULL
           && ngx_strlchr(s->data, s->data + s->len, '=') == NULL;
}


static ngx_lua_config_shape_t *
ngx_lua_config_shape(ngx_conf_t *cf, ngx_lua_config_parser_t *p,
    ngx_str_t *name)
{
    ngx_int_t                rc;
    ngx_uint_t               i;
    ngx_lua_config_shape_t  *shape;

    shape = p->schema->shapes.elts;
    if (p->schema->shapes.nelts && (name == NULL || shape[0].name.len == 0)) {
        return NULL;
    }

    for (i = 0; i < p->schema->shapes.nelts; i++) {
        if (ngx_lua_config_equal(&shape[i].name, name)) {
            return NULL;
        }
    }

    shape = ngx_array_push(&p->schema->shapes);
    if (shape == NULL) {
        return NULL;
    }

    ngx_memzero(shape, sizeof(*shape));
    if (name != NULL) {
        shape->name = *name;
    }

    rc = ngx_array_init(&shape->fields, cf->temp_pool, 2,
                        sizeof(ngx_lua_config_field_t));
    if (rc != NGX_OK) {
        return NULL;
    }

    return shape;
}


static char *
ngx_lua_config_field(ngx_conf_t *cf, ngx_lua_config_parser_t *p,
    ngx_uint_t option)
{
    u_char                   *eq;
    ngx_int_t                 cmp;
    ngx_str_t                *v, token, *choice, *choices;
    ngx_uint_t                i, j, n;
    ngx_lua_config_field_t   *f, *prev;
    ngx_lua_config_shape_t   *shape;
    ngx_lua_config_value_t    val;

    v = cf->args->elts;
    n = cf->args->nelts;
    if (!ngx_lua_config_identifier(&v[1])) {
        return "invalid field name";
    }

    shape = p->shape;
    if (shape == NULL) {
        shape = p->schema->shapes.elts;
        if (p->schema->shapes.nelts == 0) {
            shape = ngx_lua_config_shape(cf, p, NULL);
        }

        if (shape == NULL || shape->name.len) {
            return "cannot mix fields and variants";
        }
    }

    prev = shape->fields.elts;
    for (i = 0; i < shape->fields.nelts; i++) {
        if (ngx_lua_config_equal(&prev[i].name, &v[1])) {
            return "duplicate field";
        }
    }

    f = ngx_array_push(&shape->fields);
    if (f == NULL) {
        return NGX_CONF_ERROR;
    }

    ngx_memzero(f, sizeof(*f));
    f->name = v[1];
    f->option = option;
    if (n == 2) {
        f->type = NGX_LUA_CONFIG_SWITCH;
    } else {
        for (i = 1; i <= NGX_LUA_CONFIG_ADDR; i++) {
            if (ngx_lua_config_equal(&v[2], &ngx_lua_config_types[i])) {
                f->type = i;
                break;
            }
        }

        if (f->type == 0) {
            return "unknown slot type";
        }
    }

    for (i = 3; i < n; i++) {
        if (ngx_lua_config_literal(&v[i], "complex") && !f->complex) {
            f->complex = 1;
        } else if (ngx_lua_config_literal(&v[i], "optional") && !f->optional
                   && !option)
        {
            f->optional = 1;
        } else if (ngx_lua_config_literal(&v[i], "rest") && !f->rest && !option)
        {
            f->rest = 1;
        } else if (ngx_lua_config_literal(&v[i], "required") && option
                   && !f->required)
        {
            f->required = 1;
        } else {
            eq = ngx_strlchr(v[i].data, v[i].data + v[i].len, '=');
            if (eq == NULL) {
                return "unknown or duplicate field parameter";
            }

            token.data = eq + 1;
            token.len = v[i].data + v[i].len - token.data;
            if (eq - v[i].data == 4 && ngx_strncmp(v[i].data, "enum", 4) == 0) {
                if (f->choices == NULL) {
                    f->choices = ngx_array_create(cf->temp_pool, 2,
                                                  sizeof(ngx_str_t));
                    if (f->choices == NULL) {
                        return NGX_CONF_ERROR;
                    }
                }

                choice = ngx_array_push(f->choices);
                if (choice == NULL) {
                    return NGX_CONF_ERROR;
                }

                *choice = token;
            } else if (eq - v[i].data == 3 && !f->has_min
                       && ngx_strncmp(v[i].data, "min", 3) == 0)
            {
                f->has_min = 1;
                f->min = token;
            } else if (eq - v[i].data == 3 && !f->has_max
                       && ngx_strncmp(v[i].data, "max", 3) == 0)
            {
                f->has_max = 1;
                f->max = token;
            } else if (eq - v[i].data == 7 && !f->has_default
                       && ngx_strncmp(v[i].data, "default", 7) == 0)
            {
                f->has_default = 1;
                f->fallback = token;
            } else {
                return "unknown or duplicate field parameter";
            }
        }
    }

    if ((f->rest && f->optional)
        || (f->has_default && (f->rest || f->required
                               || !(option || f->optional)))
        || (f->complex && (f->type >= NGX_LUA_CONFIG_ACCESS || f->choices))
        || (f->choices && f->type >= NGX_LUA_CONFIG_PATH)
        || ((f->has_min || f->has_max)
            && (f->type < NGX_LUA_CONFIG_INT || f->type > NGX_LUA_CONFIG_MSEC)))
    {
        return "incompatible field parameters";
    }

    prev = shape->fields.elts;
    for (i = 0; i + 1 < shape->fields.nelts; i++) {
        if (prev[i].rest || (prev[i].option && !option)
            || (prev[i].optional && !f->optional))
        {
            return "incompatible positional and named arguments";
        }
    }

    if (f->has_min
        && ngx_lua_config_scalar(cf, cf->temp_pool, &cf->cycle->prefix,
                                 f->type, &f->min, &val) != NGX_OK)
    {
        return "invalid minimum";
    }

    if (f->has_max) {
        if (ngx_lua_config_scalar(cf, cf->temp_pool, &cf->cycle->prefix,
                                  f->type, &f->max, &val) != NGX_OK)
        {
            return "invalid maximum";
        }

        if (f->has_min && (ngx_lua_config_compare(cf, f, &val, &f->min, &cmp)
                           != NGX_OK || cmp < 0))
        {
            return "maximum below minimum";
        }
    }

    if (f->choices != NULL) {
        choices = f->choices->elts;
        for (i = 0; i < f->choices->nelts; i++) {
            if (ngx_lua_config_validate(cf, f, &choices[i], &val) != NGX_OK)
            {
                return "invalid enum member";
            }

            for (j = 0; j < i; j++) {
                if (ngx_lua_config_compare(cf, f, &val, &choices[j], &cmp)
                    != NGX_OK || cmp == 0)
                {
                    return "duplicate enum member";
                }
            }
        }
    }

    if (f->has_default
        && ((f->complex && ngx_strlchr(f->fallback.data,
                                       f->fallback.data + f->fallback.len, '$'))
            || ngx_lua_config_validate(cf, f, &f->fallback, &val) != NGX_OK))
    {
        return "invalid field default";
    }

    return NGX_CONF_OK;
}


char *
ngx_lua_config_schema_command(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    char                     *rv;
    ngx_str_t                *v;
    ngx_uint_t                i, bit;
    ngx_lua_config_parser_t  *p;
    ngx_lua_config_schema_t  *s;

    p = cf->handler_conf;
    v = cf->args->elts;
    s = p->schema;
    if (ngx_lua_config_literal(&cmd->name, "argument")) {
        return ngx_lua_config_field(cf, p, 0);
    }

    if (ngx_lua_config_literal(&cmd->name, "option")) {
        return ngx_lua_config_field(cf, p, 1);
    }

    if (p->shape != NULL) {
        return "not allowed in variant";
    }

    if (ngx_lua_config_literal(&cmd->name, "variant")) {
        if (!ngx_lua_config_identifier(&v[1])) {
            return "invalid variant name";
        }

        p->shape = ngx_lua_config_shape(cf, p, &v[1]);
        if (p->shape == NULL) {
            return "duplicate variant or mixed field declarations";
        }

        rv = ngx_conf_parse(cf, NULL);
        p->shape = NULL;

        return rv;
    }

    if (ngx_lua_config_literal(&cmd->name, "context")) {
        if (s->contexts) {
            return "is duplicate";
        }

        for (i = 1; i < cf->args->nelts; i++) {
            if (ngx_lua_config_literal(&v[i], "server")) {
                bit = NGX_LUA_CONFIG_SERVER;
            } else if (ngx_lua_config_literal(&v[i], "lua_upstream")) {
                bit = NGX_LUA_CONFIG_UPSTREAM;
            } else if (!p->registry->stream
                       && ngx_lua_config_literal(&v[i], "location"))
            {
                bit = NGX_LUA_CONFIG_LOCATION;
            } else if ((!p->registry->stream
                        && ngx_lua_config_literal(&v[i], "http"))
                       || (p->registry->stream
                           && ngx_lua_config_literal(&v[i], "stream")))
            {
                bit = NGX_LUA_CONFIG_TOP;
            } else {
                return "invalid context";
            }

            if (s->contexts & bit) {
                return "duplicate context";
            }

            s->contexts |= bit;
        }

    } else if (ngx_lua_config_literal(&cmd->name, "when")) {
        if (s->has_when) {
            return "is duplicate";
        }

        s->has_when = 1;
        if (ngx_lua_config_literal(&v[1], "on")) {
            s->when = 1;
        } else if (!ngx_lua_config_literal(&v[1], "off")) {
            return "invalid value";
        }

    } else if (ngx_lua_config_literal(&cmd->name, "match")) {
        if (s->has_match) {
            return "is duplicate";
        }

        s->has_match = 1;
        if (ngx_lua_config_literal(&v[1], "first") && cf->args->nelts == 2) {
            return NGX_CONF_OK;
        }

        if (!ngx_lua_config_literal(&v[1], "all")) {
            return "invalid match mode";
        }

        s->match = NGX_LUA_CONFIG_ALL;
        if (cf->args->nelts == 3) {
            s->has_merge = 1;
            if (ngx_lua_config_literal(&v[2], "merge_before")) {
                s->match = NGX_LUA_CONFIG_MERGE_BEFORE;
            } else if (ngx_lua_config_literal(&v[2], "merge_after")) {
                s->match = NGX_LUA_CONFIG_MERGE_AFTER;
            } else if (!ngx_lua_config_literal(&v[2], "default")) {
                return "invalid list inheritance mode";
            }
        }

    } else if (ngx_lua_config_literal(&cmd->name, "key")) {
        if (s->key.len || !ngx_lua_config_identifier(&v[1])) {
            return "duplicate or invalid key";
        }

        s->key = v[1];
        if (cf->args->nelts == 3) {
            if (!ngx_lua_config_literal(&v[2], "nocase")) {
                return "invalid key parameter";
            }

            s->nocase = 1;
        }

    } else {
        if (s->defaults != NULL) {
            return "is duplicate";
        }

        s->defaults = ngx_array_create(cf->temp_pool, cf->args->nelts,
                                       sizeof(ngx_str_t));
        if (s->defaults == NULL) {
            return NGX_CONF_ERROR;
        }

        for (i = 1; i < cf->args->nelts; i++) {
            v = ngx_array_push(s->defaults);
            if (v == NULL) {
                return NGX_CONF_ERROR;
            }

            *v = ((ngx_str_t *) cf->args->elts)[i];
        }
    }

    return NGX_CONF_OK;
}


char *
ngx_lua_config_declare(ngx_conf_t *cf, ngx_lua_config_registry_t *reg)
{
    char                     *rv;
    ngx_str_t                *v;
    ngx_conf_t                scf;
    ngx_uint_t                i, j, type, ordinary;
    ngx_lua_config_field_t   *f;
    ngx_lua_config_shape_t   *shape;
    ngx_lua_config_parser_t   p;
    ngx_lua_config_schema_t  *s, *prev;

    if (reg->frozen) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "lua_config_schema is frozen at %V:%ui",
                           &reg->file, reg->line);

        return NGX_CONF_ERROR;
    }

    v = cf->args->elts;
    if (!ngx_lua_config_identifier(&v[1])) {
        return "invalid schema name";
    }

    s = ngx_pcalloc(cf->temp_pool, sizeof(*s));
    if (s == NULL) {
        return NGX_CONF_ERROR;
    }

    if (ngx_array_init(&s->shapes, cf->temp_pool, 1, sizeof(*shape)) != NGX_OK)
    {
        return NGX_CONF_ERROR;
    }

    s->name = v[1];
    s->source = cf->conf_file->file.name;
    s->line = cf->conf_file->line;
    p.registry = reg;
    p.schema = s;
    p.shape = NULL;
    scf = *cf;
    scf.pool = cf->temp_pool;
    scf.ctx = NULL;
    scf.cmd_type = NGX_LUA_CONFIG_SCHEMA_CONF;
    scf.handler_conf = &p;
    scf.args = ngx_array_create(cf->temp_pool, 8, sizeof(ngx_str_t));
    if (scf.args == NULL) {
        return NGX_CONF_ERROR;
    }

    rv = ngx_conf_parse(&scf, NULL);
    if (rv != NGX_CONF_OK) {
        return rv;
    }

    if (s->contexts == 0) {
        return "requires context";
    }

    ordinary = s->contexts & ~NGX_LUA_CONFIG_UPSTREAM;
    if (s->has_merge && !(ordinary & NGX_LUA_CONFIG_LOCATION)
        && ordinary != (NGX_LUA_CONFIG_TOP|NGX_LUA_CONFIG_SERVER))
    {
        return "inheritance requires a parent configuration level";
    }

    if (s->when && !ordinary) {
        return "when requires an ordinary context";
    }

    if (s->defaults && (s->key.len || s->match != NGX_LUA_CONFIG_FIRST)) {
        return "default requires unkeyed match first";
    }

    if (!s->shapes.nelts && ngx_lua_config_shape(cf, &p, NULL) == NULL) {
        return NGX_CONF_ERROR;
    }

    if (s->key.len) {
        shape = s->shapes.elts;
        type = 0;
        for (i = 0; i < s->shapes.nelts; i++) {
            f = shape[i].fields.elts;
            for (j = 0; j < shape[i].fields.nelts; j++) {
                if (!ngx_lua_config_equal(&f[j].name, &s->key)) {
                    continue;
                }

                if (f[j].complex || f[j].rest || f[j].optional
                    || (f[j].option && !f[j].required)
                    || (f[j].type != NGX_LUA_CONFIG_STRING
                        && f[j].type != NGX_LUA_CONFIG_INT)
                    || (s->nocase && f[j].type != NGX_LUA_CONFIG_STRING)
                    || (type && type != f[j].type))
                {
                    return "invalid key field";
                }

                type = f[j].type;
                break;
            }

            if (j == shape[i].fields.nelts) {
                return "key field is missing in a variant";
            }
        }
    }

    prev = ordinary ? ngx_lua_config_schema_find(reg, &s->name, 0) : NULL;
    if (prev == NULL && (s->contexts & NGX_LUA_CONFIG_UPSTREAM)) {
        prev = ngx_lua_config_schema_find(reg, &s->name, 1);
    }

    if (prev) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "duplicate schema \"%V\", first declared at %V:%ui",
                           &s->name, &prev->source, prev->line);

        return NGX_CONF_ERROR;
    }

    if ((ordinary && ngx_lua_config_register(cf, &reg->ordinary, s) != NGX_OK)
        || ((s->contexts & NGX_LUA_CONFIG_UPSTREAM)
            && ngx_lua_config_register(cf, &reg->upstream, s) != NGX_OK))
    {
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}
