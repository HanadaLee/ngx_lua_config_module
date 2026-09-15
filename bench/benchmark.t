# vim:set ft= ts=4 sw=4 et:

use FindBin;
use Cwd qw(abs_path);

BEGIN {
    my $module_root = abs_path("$FindBin::Bin/..");
    $ENV{TEST_NGINX_RESTY_LUALIB} ||= "/usr/local/openresty/lualib";
    $ENV{TEST_NGINX_INIT_BY_LUA} =
        "package.path = '$module_root/?.lua;$module_root/lualib/?.lua;"
        . "$ENV{TEST_NGINX_RESTY_LUALIB}/?.lua;' "
        . ".. (package.path or ''); require 'resty.core'";
}

use Test::Nginx::Socket::Lua;

repeat_each(1);
plan tests => repeat_each() * blocks() * 4;

no_long_string();
run_tests();

__DATA__

=== TEST 1: benchmark legacy Lua C API against FFI API
--- http_config
    lua_init_config bench_init init-value;
    lua_config bench_static static-value;

    lua_upstream bench_backend {
        server 127.0.0.1:8080 level=2 weight=5;
        server 127.0.0.2:8081 down;
        dynamic_value $arg_value;
        timeout 250ms;
    }
--- config
    lua_config bench_dynamic $arg_value;

    location = /benchmark {
        content_by_lua_block {
            require("bench.compare").run(1000000)
        }
    }
--- request
GET /benchmark?value=dynamic-value
--- response_body_like
^subsystem=http iterations=1000000
static_get legacy_ns=[0-9.]+ ffi_ns=[0-9.]+ speedup=[0-9.]+x
dynamic_get legacy_ns=[0-9.]+ ffi_ns=[0-9.]+ speedup=[0-9.]+x
get_init_configs legacy_ns=[0-9.]+ ffi_ns=[0-9.]+ speedup=[0-9.]+x
get_upstream legacy_ns=[0-9.]+ ffi_ns=[0-9.]+ speedup=[0-9.]+x
--- error_log
lua_config_benchmark
--- no_error_log
[error]
