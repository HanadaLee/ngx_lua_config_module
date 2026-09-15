local ffi = require "ffi"


ffi.cdef[[
struct ngx_lua_config_bench_timespec {
    long tv_sec;
    long tv_nsec;
};
int clock_gettime(int clock_id,
                  struct ngx_lua_config_bench_timespec *tp);
]]


local C = ffi.C
local floor = math.floor
local format = string.format
local sort = table.sort
local tonumber = tonumber
local collectgarbage = collectgarbage

local CLOCK_MONOTONIC_RAW = 4
local clock_value = ffi.new("struct ngx_lua_config_bench_timespec[1]")


local function now_ns()
    assert(C.clock_gettime(CLOCK_MONOTONIC_RAW, clock_value) == 0)
    return tonumber(clock_value[0].tv_sec) * 1000000000
           + tonumber(clock_value[0].tv_nsec)
end


local function measure(fn, iterations)
    collectgarbage("collect")

    local checksum = 0
    local started = now_ns()

    for _ = 1, iterations do
        checksum = checksum + fn()
    end

    local elapsed = now_ns() - started
    return elapsed / iterations, checksum
end


local function median(values)
    sort(values)
    return values[floor(#values / 2) + 1]
end


local function compare_case(name, iterations, legacy_fn, ffi_fn)
    local legacy_times = {}
    local ffi_times = {}
    local legacy_checksum
    local ffi_checksum

    for _ = 1, 1000 do
        legacy_fn()
        ffi_fn()
    end

    for round = 1, 7 do
        local legacy_ns
        local ffi_ns

        if round % 2 == 1 then
            legacy_ns, legacy_checksum = measure(legacy_fn, iterations)
            ffi_ns, ffi_checksum = measure(ffi_fn, iterations)

        else
            ffi_ns, ffi_checksum = measure(ffi_fn, iterations)
            legacy_ns, legacy_checksum = measure(legacy_fn, iterations)
        end

        legacy_times[#legacy_times + 1] = legacy_ns
        ffi_times[#ffi_times + 1] = ffi_ns
    end

    assert(legacy_checksum == ffi_checksum,
           name .. " benchmark checksum mismatch")

    local legacy_ns = median(legacy_times)
    local ffi_ns = median(ffi_times)

    return format("%s legacy_ns=%.1f ffi_ns=%.1f speedup=%.3fx",
                  name, legacy_ns, ffi_ns, legacy_ns / ffi_ns)
end


local _M = {}


function _M.run(iterations)
    local legacy = require "ngx.lua_config"
    local modern = require "resty.config"

    iterations = iterations or 200000

    local upstream_iterations = floor(iterations / 20)
    local init_iterations = floor(iterations / 10)

    local cases = {
        compare_case("static_get", iterations,
            function()
                return #legacy.get("bench_static")
            end,
            function()
                return #modern.get("bench_static")
            end),

        compare_case("dynamic_get", iterations,
            function()
                return #legacy.get("bench_dynamic")
            end,
            function()
                return #modern.get("bench_dynamic")
            end),

        compare_case("get_init_configs", init_iterations,
            function()
                return #legacy.get_init_configs().bench_init
            end,
            function()
                return #modern.get_init_configs().bench_init
            end),

        compare_case("get_upstream", upstream_iterations,
            function()
                local upstream = legacy.get_upstream("bench_backend")
                return #upstream.crc32 + #upstream.servers
                       + #upstream.dynamic_value
            end,
            function()
                local upstream = modern.get_upstream("bench_backend")
                return #upstream.crc32 + #upstream.servers
                       + #upstream.dynamic_value
            end),
    }

    local header = format("subsystem=%s iterations=%d",
                          ngx.config.subsystem, iterations)
    ngx.say(header)
    ngx.log(ngx.NOTICE, "lua_config_benchmark ", header)

    for i = 1, #cases do
        ngx.say(cases[i])
        ngx.log(ngx.NOTICE, "lua_config_benchmark ", cases[i])
    end
end


return _M
