# vim:set ft= ts=4 sw=4 et:

use FindBin;
use Cwd qw(abs_path);

BEGIN {
    my $module_lualib = abs_path("$FindBin::Bin/../lualib");
    $ENV{TEST_NGINX_RESTY_LUALIB} ||= "/usr/local/openresty/lualib";
    $ENV{TEST_NGINX_INIT_BY_LUA} =
        "package.path = '$module_lualib/?.lua;"
        . "$ENV{TEST_NGINX_RESTY_LUALIB}/?.lua;' "
        . ".. (package.path or ''); require 'resty.core'";
}

use Test::Nginx::Socket::Lua;

repeat_each(1);
plan tests => repeat_each() * blocks() * 3;

no_long_string();
run_tests();

__DATA__

=== TEST 1: FFI values and init configs match the legacy API
--- http_config
    lua_init_config app ffi http separator=-;
    lua_config static_value hello;
--- config
    lua_config dynamic_value $arg_value;

    location = /t {
        content_by_lua_block {
            local legacy = require "ngx.lua_config"
            local modern = require "resty.config"
            local legacy_init = legacy.get_init_configs()
            local modern_init = modern.get_init_configs()

            ngx.say(legacy.get("static_value") == modern.get("static_value"))
            ngx.say(modern.get("static_value"))
            ngx.say(legacy.get("dynamic_value") == modern.get("dynamic_value"))
            ngx.say(modern.get("dynamic_value"))
            ngx.say(legacy.get("missing") == modern.get("missing"))
            ngx.say(legacy_init.app == modern_init.app)
            ngx.say(modern_init.app)

            local ok, err = pcall(modern.get)
            ngx.say(ok)
            ngx.say(err:find("exactly one argument expected", 1, true) ~= nil)
        }
    }
--- request
GET /t?value=world
--- response_body
true
hello
true
world
true
true
ffi-http
false
true
--- no_error_log
[error]



=== TEST 2: FFI preserves conditional fallback order
--- config
    condition selected str_eq $arg_mode ffi;

    when selected {
        lua_config target conditional;
    }

    lua_config target fallback;

    location = /t {
        content_by_lua_block {
            local legacy = require "ngx.lua_config"
            local modern = require "resty.config"
            ngx.say(legacy.get("target") == modern.get("target"))
            ngx.say(modern.get("target"))
        }
    }
--- request
GET /t?mode=ffi
--- response_body
true
conditional
--- no_error_log
[error]



=== TEST 3: FFI upstream snapshot matches the legacy API
--- http_config
    lua_upstream backend {
        server 127.0.0.1:8080 level=2 weight=5;
        server [::1]:8081 down;
        z_value last;
        connect_timeout $arg_timeout;
        a_value first;
    }
--- config
    location = /t {
        content_by_lua_block {
            local legacy = require "ngx.lua_config"
            local modern = require "resty.config"
            local old = assert(legacy.get_upstream("backend"))
            local new = assert(modern.get_upstream("backend"))

            ngx.say(old.name == new.name)
            ngx.say(#old.servers == #new.servers)

            for i = 1, #old.servers do
                local a = old.servers[i]
                local b = new.servers[i]
                ngx.say(a.host == b.host and a.port == b.port
                        and a.level == b.level and a.weight == b.weight
                        and a.down == b.down)
            end

            ngx.say(old.connect_timeout == new.connect_timeout)
            ngx.say(old.a_value == new.a_value)
            ngx.say(old.z_value == new.z_value)
            ngx.say(old.crc32 == new.crc32)
            ngx.say(modern.get_upstream("missing") == nil)
        }
    }
--- request
GET /t?timeout=250ms
--- response_body
true
true
true
true
true
true
true
true
true
--- no_error_log
[error]



=== TEST 4: FFI accepts numeric keys like luaL_checklstring
--- config
    lua_config 123 numeric;

    location = /t {
        content_by_lua_block {
            local legacy = require "ngx.lua_config"
            local modern = require "resty.config"
            ngx.say(legacy.get(123) == modern.get(123))
            ngx.say(modern.get(123))
        }
    }
--- request
GET /t
--- response_body
true
numeric
--- no_error_log
[error]
