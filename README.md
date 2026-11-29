# ngx_lua_config_module

Declare typed nginx configuration for Lua in HTTP and Stream. Lua selects records from the current configuration and reads individual fields through `resty.config`.

## Example

```nginx
http {
    lua_config_schema timeout {
        context http server location;
        argument value msec complex min=1ms;
        default 2s;
    }

    lua_config_schema server {
        context lua_upstream;
        match all;
        argument address addr;
        option weight int min=1 default=1;
        option down;
    }

    lua_upstream origin {
        server 192.0.2.10:8080 weight=2;
        server 192.0.2.11:8080;
    }

    server {
        listen 8080;
        lua_config timeout 500ms;

        location / {
            content_by_lua_block {
                local config = require "resty.config"
                local timeout = assert(config.bind("timeout"):select())
                ngx.say(tonumber(assert(timeout:get("value"))))

                local group = assert(config.upstream("origin"))
                local peers = assert(config.bind_upstream("server"):each_in(group))
                while true do
                    local peer, err = peers:next()
                    if err then error(err) end
                    if not peer then break end
                    ngx.say(peer:get("address").host)
                end
            }
        }
    }
}
```

## Installation

Build with `--add-module=/path/to/ngx_lua_config_module` and put `lualib/resty/config.lua` on the Lua package path of each enabled subsystem. HTTP requires `lua-nginx-module`; Stream requires `stream-lua-nginx-module` with the OpenResty patch exposing the Stream Lua request structure. Both use LuaJIT and `lua-resty-core`. Conditional configuration requires `ngx_expr_module`.

## Directives

### lua_config_schema

**Syntax:** `lua_config_schema name { ... }`\
**Default:** —\
**Context:** `http`, `stream`

Declares a directive. Put all schema declarations, including included files, before the first `lua_config` or `lua_upstream` in the same subsystem. HTTP and Stream have separate schemas. An ordinary directive and an upstream directive may share a name; a single declaration can also cover both namespaces.

| Schema directive | Meaning |
|---|---|
| `context context ...;` | Accepted contexts: `http` or `stream`, `server`, HTTP `location`, and `lua_upstream`. Required. |
| `argument name type [parameter ...];` | Positional field; `optional` allows omission, `rest` collects the remaining tokens. |
| `option name [type [parameter ...]];` | Named `name=value` field, or a bare switch when no type is given. `required` requires the option. |
| `variant name { ... }` | Selects a field layout by the first token. Declare fields inside each variant. |
| `when on\|off;` | Allows the ordinary directive in a `when` block. Default: `off`. |
| `match first;` | Returns the first matching record starting at the current level. The default. |
| `match all [default\|merge_before\|merge_after];` | Returns matching records. `default` takes the nearest matching level per key; `merge_before` orders parent records first and `merge_after` orders child records first. |
| `key field [nocase];` | Uses a required static string or integer field as the lookup key. `nocase` applies to ASCII string keys. |
| `default [parameter ...];` | Supplies a literal fallback record for an unkeyed `match first` directive. |

Within a level, records preserve declaration order. With `match first`, put a single unconditional fallback after any conditional records of the same key. Field defaults use `default=value`. `min=` and `max=` are inclusive numeric bounds; repeated `enum=value` entries restrict a static scalar to the listed values. Arguments and options use nginx tokens: a quoted empty string, an embedded comma and an embedded equals sign retain their values.

| Field type | Lua value |
|---|---|
| `string`, `path` | String. Relative paths use the nginx prefix. |
| `flag` | Boolean (`on` or `off`). |
| `int`, `number` | Lua number. Integers are limited to ±(2⁵³ − 1); decimal fractions use `number`. |
| `size`, `offset`, `sec`, `msec` | 64-bit FFI integer in bytes, seconds or milliseconds. |
| `access` | Numeric file mode, for example `"user:rw group:r"`. |
| `addr` | `{ host = ..., port = ... }`; no DNS lookup. A Unix socket has no port. |

Add `complex` to a string, path, flag or numeric field to enable nginx variable expansion. Expansion and validation run when Lua reads that field; other fields of the record are unaffected. `addr`, `access`, keys and enum-constrained fields are static.

### lua_config

**Syntax:** `lua_config name [parameter ...];`\
**Default:** —\
**Context:** `http`, `stream`, `server`, HTTP `location`, `when`

Sets a record in one of the contexts allowed by its schema.

### lua_upstream

**Syntax:** `lua_upstream name { ... }`\
**Default:** —\
**Context:** `http`, `stream`, `server`

Defines a named group. Each directive in the block, including `server`, requires a schema with `context lua_upstream`. A group defined at server level replaces an inherited group of the same name.

### lua_config_hash_max_size

**Syntax:** `lua_config_hash_max_size number;`\
**Default:** `lua_config_hash_max_size 512;`\
**Context:** `http`, `stream`, `server`, HTTP `location`

Sets the maximum size of the configuration lookup hash.

### lua_config_hash_bucket_size

**Syntax:** `lua_config_hash_bucket_size number;`\
**Default:** processor cache line size\
**Context:** `http`, `stream`, `server`, HTTP `location`

Sets the bucket size of the configuration lookup hash.

## Lua API

Bind directives once at Lua module scope with `config.bind(name)` or `config.bind_upstream(name)`. Bindings may be reused in the same Lua VM. `config.upstream(name)` returns the effective named group or `nil` if absent.

| Method | Result |
|---|---|
| `d:select([key])`, `d:select_in(group[, key])` | A `first` record or `nil`. Supply a key for a keyed directive. |
| `d:each([key])`, `d:each_in(group[, key])` | An iterator over `all` records. Omit the key to enumerate all keys. |
| `it:next()` | The next record, or `nil` at the end. Consume in the same request and phase. |
| `record.variant` | Variant name, or `nil` for an unbranched schema. |
| `record:get(name)` | Typed field value, or `nil` for an absent optional field. A `rest` field returns a list. |

Runtime failures return `nil, err`. In an HTTP context without request variables, such as a Lua ClientHello callback, static values remain available. A field that needs variable expansion or a record that needs a `when` condition returns `nil, err`. An unknown field, unknown directive, wrong method or wrong key type is a Lua programming error. Without a request, only static, unconditional directives restricted to the subsystem top level can be read. Resolve groups again after an internal redirect if their effective configuration may have changed. Do not share records, groups or iterators across requests or reloads.

## Tests

`util/run-tests.sh` builds both subsystems with the CI dependencies and runs the test suite. To measure the ordinary and upstream read paths separately, run `TEST_NGINX_BINARY=/path/to/nginx prove -v bench/benchmark.t` on Linux. `BENCH_ITERATIONS` controls the number of reads per round.

## License

BSD 2-Clause. See [LICENSE](LICENSE).
