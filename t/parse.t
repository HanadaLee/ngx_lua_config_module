use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $prefix = tempdir(CLEANUP => 1);
mkdir "$prefix/logs" or die $!;

sub check_value {
    my ($type, $value, $expected) = @_;
    my $ok = defined $expected;
    my $label = "$type: $value";
    $label =~ s/\0/<NUL>/g;
    $expected = '' unless $ok;

    open my $config, '>', "$prefix/nginx.conf" or die $!;
    print {$config} "error_log stderr;\nevents {}\n",
                    qq{lua_config_test_parse $type "$value" "$expected";\n};
    close $config or die $!;

    my $pid = fork();
    die $! unless defined $pid;
    if (!$pid) {
        open STDERR, '>', "$prefix/stderr" or die $!;
        exec {$nginx} $nginx, '-t', '-p', "$prefix/", '-c', "$prefix/nginx.conf";
        die $!;
    }
    waitpid $pid, 0;
    my $status = $?;
    open my $log, '<', "$prefix/stderr" or die $!;
    my $stderr = do { local $/; <$log> };
    ok($ok ? $status == 0 : ($status != 0 && $stderr =~ /invalid value/), $label)
        or diag $stderr;
}

for my $value ('0', '-1', '9007199254740991', '-9007199254740991') {
    check_value('int', $value, $value);
}
check_value('int', '-00', '0');
for my $value ('', '-', '1.0', '1e2', '1x', '9007199254740992', '-9007199254740992') {
    check_value('int', $value, undef);
}
check_value('path', '', '');
check_value('path', 'not created', "$prefix/not created");
check_value('path', '/absent/path', '/absent/path');
check_value('path', "a\0b", undef);
check_value('access', 'group:r', 0640);
check_value('access', 'user:r all:r', 0404);
check_value('access', "all:rw\tuser:r group:rw", 0466);
check_value('access', 'user:r user:rw', 0600);
for my $value ('', '  ', 'group:w', 'all:x', 'other:r', '0640', "user:r\0w",
               'user:r group:r all:r user:rw') {
    check_value('access', $value, undef);
}

done_testing();
