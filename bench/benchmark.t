use strict;
use warnings;
use Cwd qw(abs_path);
use File::Temp qw(tempdir);
use FindBin;
use IO::Socket::UNIX;
use Test::More;
use Time::HiRes qw(usleep);

my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $root = abs_path("$FindBin::Bin/..");
my $deps = $ENV{TEST_NGINX_RESTY_LUALIB} || '/usr/local/openresty/lualib';
my $prefix = tempdir(CLEANUP => 1);
my $n = $ENV{BENCH_ITERATIONS} || 10000;
die 'invalid iteration count' unless $n =~ /^\d+$/ && $n > 0;
mkdir "$prefix/logs" or die $!;
my $pid;
END { if ($pid) { kill 'TERM', $pid; waitpid $pid, 0; } }
open my $conf, '>', "$prefix/bench.conf" or die $!;
print {$conf} "user root;\n" if $> == 0;
print {$conf} <<"CONFIG";
daemon off; worker_processes 1; error_log stderr error; events {}
http {
    access_log off;
    lua_package_path '$root/?.lua;$root/lualib/?.lua;$deps/?.lua;;';
    lua_config_schema literal { context http; argument value string; }
    lua_config_schema dynamic { context http; argument value string complex; }
    lua_config_schema algorithm { context lua_upstream; argument name string; }
    lua_config_schema server { context lua_upstream; match all; argument address addr; option weight int default=1; }
    lua_config literal static; lua_config dynamic \$arg_test;
    lua_upstream origin { server 127.0.0.1:80; server 127.0.0.2:82 weight=3; algorithm round_robin; }
    server { listen unix:$prefix/http.sock; location / { content_by_lua_block { require('bench.read').run($n) } } }
}
CONFIG
close $conf or die $!;
alarm 60;
$pid = fork(); die $! unless defined $pid;
if (!$pid) { exec {$nginx} $nginx, '-p', "$prefix/", '-c', "$prefix/bench.conf"; die $!; }
my $sock;
for (1..150) {
    $sock = IO::Socket::UNIX->new(Type => SOCK_STREAM, Peer => "$prefix/http.sock");
    last if $sock;
    usleep 20000;
}
die 'worker did not start' unless $sock;
print {$sock} "GET /?test=read HTTP/1.0\r\nHost: localhost\r\n\r\n";
my $response = do { local $/; <$sock> };
close $sock;
like($response, qr{^HTTP/1\.\d 200 }, 'benchmark ran in HTTP worker');
for my $case (qw(literal dynamic group_field members)) {
    like($response, qr/^$case cpu_ns=\d+\.\d+$/m, "$case checksum and thread CPU");
}
diag((split /\r\n\r\n/, $response, 2)[1] || $response);
done_testing();
