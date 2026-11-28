# Upgrading to typed configuration

Upgrade the module, `lualib/resty/config.lua`, application consumers and nginx configuration together. Keep a matching image and configuration pair for rollback. Run `nginx -t` on the fully assembled HTTP and Stream configurations before reload.

1. Declare each ordinary directive and each upstream subdirective before the first configuration value in its subsystem. Use a separate schema in HTTP and Stream, including when they have identical syntax.
2. Replace `lua_init_config` with `lua_config` and restrict its schema to `context http;` or `context stream;` with static fields and no conditions. Bind the directive instead of enumerating initialization settings.
3. Replace `get` and whole-group `get_upstream` consumers with typed bindings. Move string splitting, list parsing and branch selection to positional fields, options and variants as appropriate. Preserve application-level defaults and failure handling. A `rest` declaration consumes separate nginx tokens, not comma-separated substrings.
4. Replace `$lua_config_*` references with explicit business variables shared by the directive and its other consumers. An unset variable need not have the same meaning as a Lua default.
5. Migrate all tests, config generators and deploy validators. Check inheritance by key, field reads in their actual phase, reload failure, and retry/subrequest behavior wherever applicable.
