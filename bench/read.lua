--- Measure the compiled configuration read paths in a running worker.
--
-- @module bench.read

local ffi = require "ffi"
local config = require "resty.config"
local collectgarbage = collectgarbage
local tonumber = tonumber
local format = string.format
local sort = table.sort

ffi.cdef[[
struct cfg_bench_timespec { long sec; long nsec; };
int clock_gettime(int clock, struct cfg_bench_timespec *value);
]]

local ts = ffi.new("struct cfg_bench_timespec[1]")
local literal = config.bind("literal")
local dynamic = config.bind("dynamic")
local member = config.bind_upstream("server")
local algorithm = config.bind_upstream("algorithm")

local function clock()
    assert(ffi.C.clock_gettime(3, ts) == 0)  -- Linux CLOCK_THREAD_CPUTIME_ID
    return tonumber(ts[0].sec) * 1e9 + tonumber(ts[0].nsec)
end

local function report(name, fn, n, expected)
    local samples = {}
    for round = 1, 7 do
        collectgarbage("collect")
        local sum = 0
        local start = clock()
        for _ = 1, n do
            sum = sum + fn()
        end
        samples[round] = (clock() - start) / n
        assert(sum == expected * n, name)
    end
    sort(samples)
    ngx.say(format("%s cpu_ns=%.1f", name, samples[4]))
end

local _M = {}

function _M.run(n)
    report("literal", function() return #literal:select():get("value") end, n, 6)
    report("dynamic", function() return #dynamic:select():get("value") end, n, 4)
    report("group_field", function()
        return #algorithm:select_in(config.upstream("origin")):get("name")
    end, n, 11)
    report("members", function()
        local it = member:each_in(config.upstream("origin"))
        local result = 0
        while true do
            local rec, err = it:next()
            if err then error(err) end
            if not rec then break end
            result = result + rec:get("weight") + rec:get("address").port
        end
        return result
    end, n, 166)
end

return _M
