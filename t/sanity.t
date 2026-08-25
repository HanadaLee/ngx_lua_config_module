# vim:set ft= ts=4 sw=4 et:

BEGIN {
    $ENV{TEST_NGINX_RESTY_LUALIB} ||= "/usr/local/openresty/lualib";
    $ENV{TEST_NGINX_INIT_BY_LUA} =
        "package.path = '$ENV{TEST_NGINX_RESTY_LUALIB}/?.lua;' "
        . ".. (package.path or ''); require 'resty.core'";
}

use Test::Nginx::Socket::Lua;

repeat_each(1);
plan tests => repeat_each() * blocks() * 3;

no_long_string();
run_tests();

__DATA__

=== TEST 1: config values, variables, separators, and init config
--- http_config
    lua_init_config app test service separator=-;
    lua_config inherited http;
--- config
    lua_config joined first $arg_part separator=|;

    location = /t {
        content_by_lua_block {
            local config = require "ngx.lua_config"
            local init = config.get_init_configs()

            ngx.say(config.get("inherited"))
            ngx.say(config.get("joined"))
            ngx.say(ngx.var.lua_config_joined)
            ngx.say(init.app)
        }
    }
--- request
GET /t?part=second
--- response_body
http
first|second
first|second
test-service
--- no_error_log
[error]



=== TEST 2: location config overrides inherited values
--- config
    lua_config scope server;

    location = /t {
        lua_config scope location;

        content_by_lua_block {
            local config = require "ngx.lua_config"
            ngx.say(config.get("scope"))
            ngx.say(ngx.var.lua_config_scope)
        }
    }
--- request
GET /t
--- response_body
location
location
--- no_error_log
[error]



=== TEST 3: first matching conditional value wins
--- config
    condition selected str_in $arg_mode alt other;

    when selected {
        lua_config target conditional;
    }

    lua_config target fallback;

    location = /t {
        content_by_lua_block {
            ngx.say(require("ngx.lua_config").get("target"))
        }
    }
--- request
GET /t?mode=alt
--- response_body
conditional
--- no_error_log
[error]



=== TEST 4: fallback is used when the condition misses
--- config
    condition selected str_in $arg_mode alt other;

    when selected {
        lua_config target conditional;
    }

    lua_config target fallback;

    location = /t {
        content_by_lua_block {
            ngx.say(require("ngx.lua_config").get("target"))
        }
    }
--- request
GET /t?mode=plain
--- response_body
fallback
--- no_error_log
[error]



=== TEST 5: Lua upstream config exposes servers and request values
--- http_config
    lua_upstream backend {
        server 127.0.0.1:8080 level=2 weight=5;
        server 127.0.0.2:8081 down;
        connect_timeout $arg_timeout;
    }
--- config
    location = /t {
        content_by_lua_block {
            local config = require "ngx.lua_config"
            local upstream = assert(config.get_upstream("backend"))
            local first = upstream.servers[1]
            local second = upstream.servers[2]

            ngx.say(upstream.name)
            ngx.say(first.host, ":", first.port, ":", first.level,
                    ":", first.weight, ":", first.down)
            ngx.say(second.host, ":", second.port, ":", second.level,
                    ":", second.weight, ":", second.down)
            ngx.say(upstream.connect_timeout)
            ngx.say(upstream.crc32:match("^[0-9a-f]+$") ~= nil)
            ngx.say(config.get_upstream("missing") == nil)
        }
    }
--- request
GET /t?timeout=250ms
--- response_body
backend
127.0.0.1:8080:2:5:false
127.0.0.2:8081:1:1:true
250ms
true
true
--- no_error_log
[error]



=== TEST 6: missing keys and argument validation
--- config
    location = /t {
        content_by_lua_block {
            local config = require "ngx.lua_config"
            local ok, err = pcall(config.get)

            ngx.say(config.get("missing") == nil)
            ngx.say(ok)
            ngx.say(err:find("exactly one argument expected", 1, true) ~= nil)
        }
    }
--- request
GET /t
--- response_body
true
false
true
--- no_error_log
[error]
