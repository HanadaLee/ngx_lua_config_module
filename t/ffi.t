use strict;
use warnings;
use FindBin;
use Cwd qw(abs_path);
use File::Temp qw(tempdir);
use IO::Socket::UNIX;
use POSIX qw(WNOHANG);
use Test::More;
use Time::HiRes qw(usleep);

my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $prefix = tempdir(CLEANUP => 1);
my $lib = abs_path("$FindBin::Bin/../lualib");
my $deps = $ENV{TEST_NGINX_RESTY_LUALIB} || '/usr/local/openresty/lualib';
my $expr = $ENV{TEST_NGINX_EXPR};
mkdir "$prefix/logs" or die $!;
chmod 0755, $prefix;
my $master;
END { if ($master) { kill 'TERM', $master; waitpid $master, 0; } }
system('openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt',
       'ec_paramgen_curve:prime256v1', '-nodes', '-days', '1', '-subj',
       '/CN=localhost', '-keyout', "$prefix/server.key", '-out', "$prefix/server.crt")
    == 0 or die 'cannot generate test certificate';
my $version = 0;
sub configure {
    my ($suffix) = @_;
    open my $fh, '>', "$prefix/nginx.conf" or die $!;
    print {$fh} "user root;\n" if $> == 0;
    print {$fh} "daemon off; worker_processes 1; error_log $prefix/logs/error.log notice; events {}\n";
    for my $sub (qw(http stream)) {
        my $v = $sub eq 'http' ? '$arg_v' : '$hostname';
        my $ctx = $sub eq 'http' ? 'http server location' : 'stream server';
        print {$fh} "$sub { lua_package_path '$lib/?.lua;$deps/?.lua;;';\n";
        print {$fh} "lua_config_schema fixed { context $sub; argument n int; default $version; }\n";
        print {$fh} "lua_config_schema actions { context $ctx; match all merge_before; argument name string; }\n";
        print {$fh} "lua_config_schema empty { context $ctx; match all merge_before; argument name string; }\n";
        print {$fh} "lua_config_schema items { context $ctx; match all; key name nocase; argument name string; argument val int; }\n";
        print {$fh} "lua_config_schema item { context $ctx; key n; argument n int; argument x string complex; }\n";
        print {$fh} "lua_config_schema server { context lua_upstream; match all; argument peer addr; option weight int min=1 default=1; option down; }\n";
        print {$fh} "lua_config_schema options { context lua_upstream; variant off {} variant learn { option a string complex required; option b size complex required; } }\n";
        print {$fh} "lua_config_schema total { context $ctx; match all merge_after; argument value int; }\n";
        print {$fh} "lua_config_schema inherited { context $ctx; argument value string; }\n";
        if ($sub eq 'http') {
            print {$fh} 'lua_config_schema sticky { context lua_upstream; variant learn { option lookup string complex required; option create string complex required; } } ';
        }
        print {$fh} "lua_config_schema score { context http; argument value number complex min=-0.5 max=1.25; }\n" if $sub eq 'http';
        print {$fh} "lua_config_schema words { context $sub; argument values string rest; }\n";
        print {$fh} "lua_config_schema conditional { context $ctx; when on; argument value string; }\n" if $expr;
        if ($sub eq 'http' && $expr) {
            print {$fh} 'lua_config_schema flags { context http server; when on; match all; argument name string; } ';
            print {$fh} 'lua_config_schema keys { context http server; when on; match all; key name; argument name string; } ';
        }
        print {$fh} 'lua_config score $arg_score; ' if $sub eq 'http';
        print {$fh} 'lua_config inherited root; lua_config total 1; ';
        print {$fh} 'lua_config words "x=y,z" "" $literal; lua_config actions parent; lua_config items A 1; lua_config items B 2; ';
        print {$fh} "lua_config item 40 $v; lua_upstream app { server 127.0.0.1:81; server unix:/sock down weight=2; options learn a=$v b=bad-\${hostname}; }\n";
        if ($sub eq 'http') {
            print {$fh} "server { listen unix:$prefix/tls.sock ssl; ssl_certificate $prefix/server.crt; ssl_certificate_key $prefix/server.key;\n";
            print {$fh} 'lua_config item 41 "v$1"; ';
            if ($expr) {
                print {$fh} <<'WHEN';
                expr yes str_eq a a;
                when yes { lua_config conditional yes; lua_config flags x; lua_config keys x; }
                lua_config conditional fallback;
WHEN
            }
            print {$fh} <<'HELLO';
                ssl_client_hello_by_lua_block {
                    local c = require 'resty.config'
                    assert(c.bind('inherited'):select():get('value') == 'root')
                    local value, err = c.bind('item'):select(41):get('x')
                    assert(value == nil and err == 'invalid or unavailable field: x', err)
HELLO
            if ($expr) {
                print {$fh} <<'CONDITIONS';
                    local v, err = c.bind('conditional'):select()
                    assert(v == nil and err == 'condition unavailable: conditional')
                    for _, name in ipairs({'flags', 'keys'}) do
                        local it = assert(c.bind(name):each())
                        v, err = it:next()
                        assert(v == nil and err == 'condition unavailable: ' .. name)
                        v, err = it:next()
                        assert(v == nil and err == nil)
                    end
CONDITIONS
            }
            print {$fh} <<'HTTPS';
                }
                location / { content_by_lua_block {
                    local c = require 'resty.config'
                    assert(c.bind('item'):select(41):get('x') == 'v')
                    ngx.say('tls-ok')
                } }
            }
HTTPS
            print {$fh} 'lua_upstream learned { sticky learn create=$upstream_cookie_session lookup=$cookie_session; } ';
            print {$fh} "server { listen unix:$prefix/origin.sock; add_header Set-Cookie 'session=issued; Path=/'; return 200 origin; }\n";
        }
        print {$fh} qq{init_by_lua_block { local c=require'resty.config'; assert(assert(c.bind('fixed'):select()):get('n')==$version); assert(not pcall(require,'ngx.lua_config')); assert(c.get==nil and c.get_init_configs==nil and c.get_upstream==nil) }\n};
        print {$fh} "lua_shared_dict ${sub}_config_test 32k;\n";
        print {$fh} <<'INIT_WORKER';
        init_worker_by_lua_block {
            local c = require 'resty.config'
            local fixed = c.bind('fixed')
            local function test_context()
                local group, err = c.upstream('app'); assert(group == nil and err)
                local dyn, why = c.bind('item'):select(40); assert(dyn == nil and why)
                return assert(fixed:select()):get('n')
            end
            local value = test_context()
            assert(ngx.timer.at(0, function(premature)
                if premature then return end
                assert(test_context() == value)
                assert(ngx.shared[ngx.config.subsystem .. '_config_test']:set('timer', value))
            end))
        }
INIT_WORKER
        print {$fh} "server { listen unix:$prefix/$sub.sock; lua_config actions child; lua_config total 2; lua_config items a 7; lua_config items A 8;\n";
        print {$fh} "expr yes str_eq \$hostname \$hostname; when yes { lua_config conditional matched; } lua_config conditional fallback;\n" if $expr;
        if ($sub eq 'http') {
            print {$fh} "location = /learn { proxy_pass http://unix:$prefix/origin.sock:/;\n";
            print {$fh} <<'LOCATIONS';
                access_by_lua_block {
                    local c = require 'resty.config'
                    local rule = assert(c.bind_upstream('sticky'):select_in(c.upstream('learned')))
                    assert(rule.variant == 'learn' and rule:get('lookup') == 'arrived')
                    ngx.ctx.rule = rule
                }
                header_filter_by_lua_block {
                    ngx.header['X-Learned'] = assert(ngx.ctx.rule:get('create'))
                }
            }

            location = /inner {
                lua_config inherited inner;
                lua_config actions leaf;
                lua_config empty other;
                content_by_lua_block {
                    local c = require 'resty.config'
                    local it = c.bind('actions'):each()
                    for _, name in ipairs({'parent', 'child', 'leaf'}) do
                        assert(it:next():get('name') == name)
                    end
                    assert(it:next() == nil)
                    ngx.say(assert(c.bind('inherited'):select()):get('value'))
                }
            }
            location = /jump { content_by_lua_block { return ngx.exec('/inner') } }
            location / {
LOCATIONS
        }
        print {$fh} "content_by_lua_block {\n";
        print {$fh} <<'LUA';
            local c = require 'resty.config'
            local function values(it, name)
                local out = {}
                while true do
                    local x, err = it:next()
                    assert(not err, err)
                    if not x then break end
                    out[#out+1] = x:get(name)
                end
                return table.concat(out, '/')
            end
            local v = assert(c.bind('item'):select(40)):get('x')
            assert(v == (ngx.config.subsystem == 'http' and 'test' or ngx.var.hostname))
            assert(not pcall(function() return c.bind('item'):select('40') end))
            assert(c.bind('item'):select(404) == nil)
            assert(values(assert(c.bind('total'):each()), 'value')=='2/1')
            if ngx.config.subsystem == 'http' then
                local ref = assert(c.bind('score'):select())
                for _, n in ipairs({'-0.5','1.25','1.251','invalid','0.75'}) do
                    ngx.req.set_uri_args({v='test',score=n})
                    local value, err = ref:get('value')
                    if n == '1.251' or n == 'invalid' then
                        assert(not value and err)
                    else
                        assert(value == tonumber(n) and not err)
                    end
                end
                assert(ngx.location.capture('/inner').body=='inner\n')
                assert(c.bind('inherited'):select():get('value')=='root')
            end
            local actions = c.bind('actions')
            local first = assert(actions:each())
            assert(first:next():get('name') == 'parent')
            assert(values(assert(actions:each()), 'name')=='parent/child')
            assert(values(first, 'name') == 'child')
            assert(c.bind('empty'):each():next() == nil)
            local items = c.bind('items')
            assert(values(assert(items:each()), 'val')=='7/8/2')
            assert(values(assert(items:each('A')), 'val')=='7/8')
            local words = assert(c.bind('words'):select()):get('values')
            assert(#words == 3 and words[1]=='x=y,z' and words[2]=='' and words[3]=='$literal')
            local g = assert(c.upstream('app'))
            assert(c.upstream('absent') == nil)
            local servers = assert(c.bind_upstream('server'):each_in(g))
            local one = assert(servers:next()); local two = assert(servers:next())
            assert(one:get('peer').host=='127.0.0.1' and one:get('peer').port==81)
            assert(not one:get('down') and two:get('down') and two:get('weight')==2)
            assert(two:get('peer').host=='unix:/sock' and two:get('peer').port==nil)
            local rule = assert(c.bind_upstream('options'):select_in(g))
            assert(rule.variant=='learn' and rule:get('a') == v)
            local value, err = rule:get('b'); assert(not value and err)
LUA
        print {$fh} "assert(assert(c.bind('conditional'):select()):get('value')=='matched')\n" if $expr;
        print {$fh} "if ngx.shared.${sub}_config_test:get('timer') ~= $version then return end\n";
        print {$fh} "ngx.say('ok:',assert(c.bind('fixed'):select()):get('n'))\n}\n";
        print {$fh} '} ' if $sub eq 'http'; print {$fh} "} }\n";
    }
    print {$fh} $suffix if $suffix;
    close $fh;
}
sub probe {
    my ($sub, $uri) = @_;
    $uri ||= '/?v=test';
    my $sock = IO::Socket::UNIX->new(Type => SOCK_STREAM, Peer => "$prefix/$sub.sock");
    return '' unless $sock;
    $sock->autoflush(1);
    print {$sock} "GET $uri HTTP/1.0\r\nHost: localhost\r\nCookie: session=arrived\r\n\r\n" if $sub eq 'http';
    my $data = do { local $/; <$sock> }; close $sock;
    return $data || '';
}
sub ready {
    my ($sub, $rev) = @_;
    for (1..75) { return 1 if probe($sub) =~ /ok:$rev\n\z/; usleep(20000); }
    return 0;
}
alarm 60;
configure();
$master = fork(); die $! unless defined $master;
if (!$master) { exec {$nginx} $nginx, '-p', "$prefix/", '-c', "$prefix/nginx.conf"; die $!; }
for my $sub (qw(http stream)) { ok(ready($sub,0), "$sub: typed reads, iteration and scopes"); }
open my $https, '-|', 'curl', '-kfsS', '--noproxy', '*', '--max-time', '5',
    '--unix-socket', "$prefix/tls.sock", 'https://localhost/' or die $!;
is(do { local $/; <$https> }, "tls-ok\n", 'TLS callback handles unavailable variables; HTTP reads remain available');
ok(close($https), 'TLS connection completed');
like(probe('http', '/learn'), qr/^X-Learned: issued\r$/mi, 'selected record reads the issued upstream cookie at response time');
like(probe('http', '/jump'), qr/inner\n\z/, 'internal redirect selects target location');
$version=1; configure(); kill 'HUP',$master;
for my $sub (qw(http stream)) { ok(ready($sub,1), "$sub: fresh VM and cycle after reload"); }
configure('invalid_outer_directive;'); kill 'HUP',$master;
my $rejected; for (1..75) { open my $lg,'<',"$prefix/logs/error.log" or die $!; $rejected=do { local $/; <$lg> } =~ /unknown directive "invalid_outer_directive"/; last if $rejected; usleep(20000); }
ok($rejected,'reload actually rejected');
for my $sub (qw(http stream)) { ok(ready($sub,1), "$sub: rejected reload preserves configuration"); }
if (!Test::More->builder->is_passing) { open my $lg,'<',"$prefix/logs/error.log"; my @lines=<$lg>; diag join('', @lines[-15..-1]) if @lines>=15; }
done_testing();
