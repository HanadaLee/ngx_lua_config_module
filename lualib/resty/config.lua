-- Read compiled HTTP or Stream configuration through the subsystem FFI.
--
-- @module resty.config

local ffi = require "ffi"
local base = require "resty.core.base"
local C = ffi.C
local new = ffi.new
local str = ffi.string
local cast = ffi.cast
local tonumber = tonumber
local type = type
local error = error
local setmetatable = setmetatable
local floor = math.floor
local format = string.format
local lower = string.lower
local gsub = string.gsub
local get_request = base.get_request
local get_phase = ngx.get_phase
local subsystem = ngx.config.subsystem


ffi.cdef[[
typedef struct cfg_schema_main cfg_schema_main;
typedef struct cfg_schema_rule cfg_schema_rule;
typedef struct cfg_schema_scope {
    const struct cfg_schema_scope *parent;
} cfg_schema_scope;
typedef struct {
    uintptr_t id;
    ngx_str_t variant_name;
} cfg_schema_layout;
typedef struct {
    ngx_str_t text;
    int64_t integer;
    double number;
    uintptr_t port;
} cfg_schema_value;
typedef struct {
    cfg_schema_value value;
    const void *script;
} cfg_schema_item;
typedef struct {
    const cfg_schema_item *items;
    size_t count;
} cfg_schema_cell;
typedef struct cfg_schema_record {
    const cfg_schema_layout *layout;
    const cfg_schema_cell *cells;
    const struct cfg_schema_record *next_record;
    const struct cfg_schema_record *next_key;
    ngx_str_t normalized_key;
    uintptr_t condition;
} cfg_schema_record;
uintptr_t ngx_lua_config_field_index(const cfg_schema_layout *, const char *,
    size_t, int *);
const cfg_schema_record *ngx_lua_config_ffi_level(const cfg_schema_scope *,
    const cfg_schema_rule *, const char *, size_t);
]]

local prefix = "ngx_" .. subsystem .. "_lua_config_ffi_"
local rt = subsystem == "http" and "ngx_http_request_t" or "ngx_stream_lua_request_t"
local declarations = [[
const cfg_schema_main *@main(REQUEST *);
const cfg_schema_rule *@bind(const cfg_schema_main *, const char *, size_t, int, int *);
const cfg_schema_scope *@scope(REQUEST *, const cfg_schema_rule *);
const cfg_schema_scope *@group(REQUEST *, const char *, size_t);
int @find(REQUEST *, const cfg_schema_scope *, const cfg_schema_rule *,
    const char *, size_t, const cfg_schema_record **);
int @next(REQUEST *, const cfg_schema_record *, int, const cfg_schema_record **);
int @matches(REQUEST *, const cfg_schema_record *);
int @read(REQUEST *, const cfg_schema_record *, uintptr_t, size_t, cfg_schema_value *);
]]
ffi.cdef((declarations:gsub("@", prefix):gsub("REQUEST", rt)))

local main
local get_main = C[prefix .. "main"]
local bind = C[prefix .. "bind"]
local scope = C[prefix .. "scope"]
local group = C[prefix .. "group"]
local find = C[prefix .. "find"]
local hit = C[prefix .. "next"]
local matches = C[prefix .. "matches"]
local read = C[prefix .. "read"]
local OK, ERROR = ngx.OK, ngx.ERROR
local record = new("const cfg_schema_record *[1]")
local flags = new("int[4]")
local unconditional = cast("uintptr_t", -1)
local out = new("cfg_schema_value[1]")
local scope_pointer = ffi.typeof("const cfg_schema_scope *")
local metadata = {}
local methods = {}
local cursor = {}
local group_cursor = {}
local directive_mt = { __index = methods }
local cursor_mt = { __index = cursor }
local group_cursor_mt = { __index = group_cursor }
local _M = {}

local function request()
    local r = get_request()
    if r ~= nil then
        local phase = get_phase()
        if phase ~= "timer" and phase ~= "init_worker" and phase ~= "exit_worker" then
            return r
        end
    end
end

-- Stream's Lua get_phase is a C/Lua call. Normal connections never belong
-- to timers or worker initialization. For a synthetic connection use the
-- phase itself: SSL callbacks also use synthetic connections.
if subsystem == "stream" then
    ffi.cdef[[
    int ngx_stream_lua_config_ffi_has_connection(ngx_stream_lua_request_t *r);
    ]]
    local has_connection = C.ngx_stream_lua_config_ffi_has_connection
    request = function()
        local r = get_request()
        if r ~= nil then
            if has_connection(r) ~= 0 then
                return r
            end
            local phase = get_phase()
            if phase ~= "timer" and phase ~= "init_worker" and phase ~= "exit_worker" then
                return r
            end
        end
    end
end

local function as_string(s)
    if s.len == 0 then
        return ""
    end
    return str(s.data, s.len)
end

local function layout_meta(rec)
    local id = tonumber(rec.layout.id)
    local meta = metadata[id]
    if not meta then
        meta = { fields = {} }
        if rec.layout.variant_name.len ~= 0 then
            meta.variant = as_string(rec.layout.variant_name)
        end
        metadata[id] = meta
    end
    return meta
end

local readers = {
    function(v) return as_string(v.text) end,
    function(v) return v.integer ~= 0 end,
    function(v) return tonumber(v.integer) end,
    function(v) return v.number end,
    function(v) return v.integer end,
}
readers[6], readers[7], readers[8] = readers[5], readers[5], readers[5]
readers[9], readers[10], readers[12] = readers[1], readers[3], readers[2]
readers[11] = function(v)
    local port = tonumber(v.port)
    return { host = as_string(v.text), port = port ~= 0 and port or nil }
end

local function read_item(rec, field, index)
    local cell = rec.cells[field.index]
    if index >= cell.count then
        return nil
    end
    local item = cell.items + index
    if item.script == nil then
        local value = field.read(cast("const cfg_schema_value *", item))
        return value
    end
    if read(request(), rec, field.index, index, out) ~= 0 then
        return nil, "invalid or unavailable field: " .. field.name
    end
    return field.read(out + 0)
end

local function get(rec, name)
    if type(name) ~= "string" then
        error("string field name expected", 2)
    end
    local fields = layout_meta(rec).fields
    local field = fields[name]
    if not field then
        local idx = C.ngx_lua_config_field_index(rec.layout, name, #name, flags)
        if idx == cast("uintptr_t", -1) then
            error("unknown configuration field: " .. name, 2)
        end
        field = { name = name, read = readers[flags[0]], rest = flags[1] ~= 0,
                  index = tonumber(idx) }
        fields[name] = field
    end
    if not field.rest then
        local value, err = read_item(rec, field, 0)
        if err then
            return nil, err
        end
        return value
    end
    local count = tonumber(rec.cells[field.index].count)
    local values = base.new_tab(count, 0)
    for i = 1, count do
        local value, err = read_item(rec, field, i - 1)
        if err then
            return nil, err
        end
        values[i] = value
    end
    return values
end

ffi.metatype("cfg_schema_record", { __index = function(rec, name)
    if name == "get" then
        return get
    elseif name == "variant" then
        return layout_meta(rec).variant
    end
    error("unknown record property: " .. name, 2)
end })

local function resolve(d)
    if d.rule then
        return
    end
    if main == nil then
        local r = get_request()
        if r == nil and get_phase() ~= "init" then
            error("configuration is unavailable in this phase", 3)
        end
        main = get_main(r)
        if main == nil then
            error("configuration is unavailable in this VM", 3)
        end
    end
    local rule = bind(main, d.name, #d.name, d.upstream and 1 or 0, flags)
    if rule == nil then
        error("unknown configuration directive in this namespace: " .. d.name, 3)
    end
    d.rule, d.mode, d.key_type, d.nocase = rule, flags[0], flags[1], flags[2] ~= 0
    d.fixed = flags[3] ~= 0
end

local function binding(name, upstream)
    if type(name) ~= "string" or name == "" then
        error("directive name expected", 3)
    end
    return setmetatable({ name = name, upstream = upstream }, directive_mt)
end

function _M.bind(name)
    return binding(name, false)
end

function _M.bind_upstream(name)
    return binding(name, true)
end

function _M.upstream(name)
    if type(name) ~= "string" then
        error("upstream name expected", 2)
    end
    local r = request()
    if not r then
        return nil, "upstream lookup requires a request or session"
    end
    local g = group(r, name, #name)
    if g ~= nil then
        return g
    end
end

local function normalized(d, key, all)
    if key == nil and (all or d.key_type == 0) then
        return nil
    end
    if d.key_type == 3 and type(key) == "number" and key == floor(key)
        and key >= -9007199254740991 and key <= 9007199254740991
    then
        return key == 0 and "0" or format("%.0f", key)
    end
    if d.key_type == 1 and type(key) == "string" and key ~= "" then
        return d.nocase and (gsub(key, "[A-Z]+", lower)) or key
    end
    error("invalid key for directive: " .. d.name, 3)
end

local function select_record(d, g, key, all, upstream)
    resolve(d)
    if d.upstream ~= upstream or (d.mode ~= 0) ~= all then
        error("invalid selection method for directive: " .. d.name, 3)
    end
    if upstream and (not ffi.istype(scope_pointer, g) or g == nil) then
        error("upstream group handle expected", 3)
    end
    local k = normalized(d, key, all)
    local r = request()
    if upstream and not r then
        return nil, "upstream lookup requires a request or session"
    end
    if not r and not d.fixed and not upstream then
        return nil, "directive requires a request or session: " .. d.name
    end
    if not all then
        local rc = find(r, g, d.rule, k, k and #k or 0, record)
        if rc == OK then
            return record[0]
        elseif rc == ERROR then
            return nil, "condition unavailable: " .. d.name
        end
        return nil
    end
    if upstream then
        local first = C.ngx_lua_config_ffi_level(g, d.rule, k, k and #k or 0)
        return setmetatable({ pending = first, keyed = k ~= nil, owner = r,
                              phase = get_phase() }, group_cursor_mt)
    end
    local loc = scope(r, d.rule)
    local it = setmetatable({ d = d, key = k, owner = r, phase = get_phase(),
                              loc = loc, generation = 0 }, cursor_mt)
    if d.mode == 2 then
        local levels = {}
        while loc ~= nil do
            levels[#levels + 1] = loc
            loc = loc.parent
        end
        it.levels, it.pos, it.loc = levels, #levels, nil
    elseif d.mode == 1 and d.key_type ~= 0 and k == nil then
        it.seen = {}
    end
    return it
end

function methods:select(key)
    return select_record(self, nil, key, false, false)
end

function methods:select_in(g, key)
    return select_record(self, g, key, false, true)
end

function methods:each(key)
    return select_record(self, nil, key, true, false)
end

function methods:each_in(g, key)
    return select_record(self, g, key, true, true)
end

-- Named groups have no parent and cannot contain conditional records.
function group_cursor:next()
    local v = self.pending
    if v == nil then
        return nil
    end
    if get_request() ~= self.owner or get_phase() ~= self.phase then
        self.pending = nil
        return nil, "configuration iterator used outside its original context"
    end
    if self.keyed then
        self.pending = v.next_key
    else
        self.pending = v.next_record
    end
    return v
end

function cursor:next()
    if self.done then
        return nil
    end
    local r = get_request()
    local phase = get_phase()
    if phase == "timer" or phase == "init_worker" or phase == "exit_worker" then
        r = nil
    end
    if self.owner ~= r or self.phase ~= phase then
        self.done = true
        return nil, "configuration iterator used outside its original context"
    end
    local d = self.d
    while true do
        local v = self.pending
        if v ~= nil then
            -- Do not evaluate a shadowed parent's condition.
            if self.seen then
                local key = as_string(v.normalized_key)
                local generation = self.seen[key]
                if generation and generation ~= self.generation then
                    self.pending = v.next_record
                else
                    self.pending = v.next_record
                    local rc = v.condition == unconditional and 1 or matches(r, v)
                    if rc == ERROR then
                        self.done = true
                        return nil, "condition unavailable: " .. d.name
                    end
                    if rc ~= 0 then
                        self.seen[key] = self.generation
                        return v
                    end
                end
            else
                if v.condition ~= unconditional then
                    local rc = hit(r, v, self.key and 1 or 0, record)
                    if rc == ERROR then
                        self.done = true
                        return nil, "condition unavailable: " .. d.name
                    end
                    v = rc == OK and record[0] or nil
                end
                if v ~= nil then
                    self.pending = self.key and v.next_key or v.next_record
                    self.matched = true
                    return v
                end
                self.pending = nil
            end
        else
            if self.matched and d.mode == 1 then
                self.done = true
                return nil
            end
            local loc
            if self.levels then
                loc = self.levels[self.pos]
                self.pos = self.pos - 1
            else
                loc = self.loc
                if loc ~= nil then
                    self.loc = loc.parent
                end
            end
            if loc == nil then
                self.done = true
                return nil
            end
            self.generation = self.generation + 1
            self.pending = C.ngx_lua_config_ffi_level(loc, d.rule, self.key,
                                                      self.key and #self.key or 0)
        end
    end
end

return _M
