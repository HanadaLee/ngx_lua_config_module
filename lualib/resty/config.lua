-- resty.config LuaJIT FFI API shared by the HTTP and Stream modules.
local ffi = require "ffi"
local base = require "resty.core.base"


local C = ffi.C
local ffi_new = ffi.new
local ffi_str = ffi.string
local ffi_typeof = ffi.typeof
local new_tab = base.new_tab
local get_request = base.get_request
local select = select
local type = type
local tostring = tostring
local tonumber = tonumber
local error = error
local subsystem = ngx.config.subsystem


if not pcall(ffi_typeof, "ngx_lua_config_ffi_server_t") then
    ffi.cdef[[
    typedef struct {
        ngx_str_t   host;
        uintptr_t   port;
        uintptr_t   level;
        uintptr_t   weight;
        uintptr_t   down;
    } ngx_lua_config_ffi_server_t;

    typedef struct {
        ngx_str_t   key;
        ngx_str_t   value;
    } ngx_lua_config_ffi_keyval_t;
    ]]
end


local config_get
local config_get_init_configs
local config_get_upstream


if subsystem == "http" then
    ffi.cdef[[
    int ngx_http_lua_config_ffi_get(ngx_http_request_t *r,
        const unsigned char *name, size_t name_len, unsigned char **value,
        size_t *value_len, char **err);

    int ngx_http_lua_config_ffi_get_init_configs(
        ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
        char **err);

    int ngx_http_lua_config_ffi_get_upstream(ngx_http_request_t *r,
        const unsigned char *name, size_t name_len,
        ngx_lua_config_ffi_server_t *servers, size_t *server_count,
        ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
        unsigned char *crc32, size_t crc32_len, char **err);
    ]]

    config_get = C.ngx_http_lua_config_ffi_get
    config_get_init_configs =
        C.ngx_http_lua_config_ffi_get_init_configs
    config_get_upstream = C.ngx_http_lua_config_ffi_get_upstream

elseif subsystem == "stream" then
    ffi.cdef[[
    int ngx_stream_lua_config_ffi_get(ngx_stream_lua_request_t *r,
        const unsigned char *name, size_t name_len, unsigned char **value,
        size_t *value_len, char **err);

    int ngx_stream_lua_config_ffi_get_init_configs(
        ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
        char **err);

    int ngx_stream_lua_config_ffi_get_upstream(ngx_stream_lua_request_t *r,
        const unsigned char *name, size_t name_len,
        ngx_lua_config_ffi_server_t *servers, size_t *server_count,
        ngx_lua_config_ffi_keyval_t *configs, size_t *config_count,
        unsigned char *crc32, size_t crc32_len, char **err);
    ]]

    config_get = C.ngx_stream_lua_config_ffi_get
    config_get_init_configs =
        C.ngx_stream_lua_config_ffi_get_init_configs
    config_get_upstream = C.ngx_stream_lua_config_ffi_get_upstream

else
    error("unsupported subsystem: " .. tostring(subsystem))
end


local FFI_OK = base.FFI_OK
local FFI_DECLINED = base.FFI_DECLINED
local value_ptr = ffi_new("unsigned char *[1]")
local value_len = ffi_new("size_t[1]")
local errmsg = base.get_errmsg_ptr()
local server_count = ffi_new("size_t[1]")
local config_count = ffi_new("size_t[1]")
local crc32_buf = ffi_new("unsigned char[8]")

local server_buf
local server_capacity = 0
local upstream_config_buf
local upstream_config_capacity = 0
local init_config_buf
local init_config_capacity = 0


local function get_string_argument(...)
    if select("#", ...) ~= 1 then
        error("exactly one argument expected", 3)
    end

    local value = ...
    local value_type = type(value)

    if value_type == "string" then
        return value
    end

    if value_type == "number" then
        return tostring(value)
    end

    error("string expected, got " .. value_type, 3)
end


local function get_ffi_error(default)
    local err = errmsg[0]
    if err ~= nil then
        return ffi_str(err)
    end

    return default
end


local function ensure_server_buffer(required)
    if required > server_capacity then
        server_buf = ffi_new("ngx_lua_config_ffi_server_t[?]", required)
        server_capacity = required
    end

    return server_buf
end


local function ensure_upstream_config_buffer(required)
    if required > upstream_config_capacity then
        upstream_config_buf =
            ffi_new("ngx_lua_config_ffi_keyval_t[?]", required)
        upstream_config_capacity = required
    end

    return upstream_config_buf
end


local function ensure_init_config_buffer(required)
    if required > init_config_capacity then
        init_config_buf = ffi_new("ngx_lua_config_ffi_keyval_t[?]", required)
        init_config_capacity = required
    end

    return init_config_buf
end


local _M = new_tab(0, 4)
_M._VERSION = "0.1.0"


function _M.get(...)
    local name = get_string_argument(...)
    local r = get_request()

    if r == nil then
        return nil
    end

    local rc = config_get(r, name, #name, value_ptr, value_len, errmsg)
    if rc == FFI_OK then
        return ffi_str(value_ptr[0], value_len[0])
    end

    return nil
end


function _M.get_init_configs()
    config_count[0] = 0

    local rc = config_get_init_configs(nil, config_count, errmsg)
    if rc ~= FFI_OK then
        error(get_ffi_error("failed to get init config count"), 2)
    end

    local required = tonumber(config_count[0])
    local configs = new_tab(0, required)

    if required == 0 then
        return configs
    end

    local buf = ensure_init_config_buffer(required)
    config_count[0] = init_config_capacity
    rc = config_get_init_configs(buf, config_count, errmsg)
    if rc ~= FFI_OK then
        error(get_ffi_error("failed to get init configs"), 2)
    end

    for i = 0, required - 1 do
        local entry = buf[i]
        local key = ffi_str(entry.key.data, entry.key.len)
        configs[key] = ffi_str(entry.value.data, entry.value.len)
    end

    return configs
end


function _M.get_upstream(...)
    local name = get_string_argument(...)
    local r = get_request()

    if r == nil then
        return nil
    end

    server_count[0] = 0
    config_count[0] = 0

    local rc = config_get_upstream(r, name, #name, nil, server_count, nil,
                                   config_count, nil, 0, errmsg)
    if rc == FFI_DECLINED then
        return nil
    end

    if rc ~= FFI_OK then
        error(get_ffi_error("failed to get upstream sizes"), 2)
    end

    local required_servers = tonumber(server_count[0])
    local required_configs = tonumber(config_count[0])
    local servers_out = ensure_server_buffer(required_servers)
    local configs_out = ensure_upstream_config_buffer(required_configs)

    server_count[0] = server_capacity
    config_count[0] = upstream_config_capacity

    rc = config_get_upstream(r, name, #name, servers_out, server_count,
                             configs_out, config_count, crc32_buf, 8, errmsg)
    if rc ~= FFI_OK then
        error(get_ffi_error("failed to get upstream"), 2)
    end

    local result = new_tab(0, 3 + required_configs)
    local servers = new_tab(required_servers, 0)

    result.name = name

    for i = 0, required_servers - 1 do
        local entry = servers_out[i]
        local server = new_tab(0, 5)

        server.host = ffi_str(entry.host.data, entry.host.len)
        server.port = tonumber(entry.port)
        server.level = tonumber(entry.level)
        server.weight = tonumber(entry.weight)
        server.down = entry.down ~= 0
        servers[i + 1] = server
    end

    result.servers = servers

    for i = 0, required_configs - 1 do
        local entry = configs_out[i]
        local key = ffi_str(entry.key.data, entry.key.len)
        result[key] = ffi_str(entry.value.data, entry.value.len)
    end

    result.crc32 = ffi_str(crc32_buf, 8)

    return result
end


return _M
