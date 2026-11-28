use strict;
use warnings;
use File::Temp qw(tempdir);
use Test::More;

my $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
my $prefix = tempdir(CLEANUP => 1);
mkdir "$prefix/logs" or die $!;

sub check {
    my ($label, $subsystem, $body, $error) = @_;
    open my $file, '>', "$prefix/nginx.conf" or die $!;
    print {$file} "error_log stderr; events {} $subsystem { $body }\n";
    close $file or die $!;
    my $pid = fork();
    die $! unless defined $pid;
    if (!$pid) {
        open STDERR, '>', "$prefix/log" or die $!;
        exec {$nginx} $nginx, '-t', '-p', "$prefix/", '-c', "$prefix/nginx.conf";
        die $!;
    }
    waitpid $pid, 0;
    my $status = $?;
    open my $log, '<', "$prefix/log" or die $!;
    my $msg = do { local $/; <$log> };
    ok(defined($error) ? ($status != 0 && $msg =~ $error) : $status == 0,
       "$subsystem: $label") or diag $msg;
}

for my $sub (qw(http stream)) {
    my $ctx = "context $sub;";
    my $schema = "lua_config_schema x { $ctx argument n int; }";
    my $field = sub { return "lua_config_schema x { $ctx $_[0] }" };
    check('literal', $sub, "$schema lua_config x -23;", undef);
    check('undeclared', $sub, 'lua_config x one;', qr/unknown Lua directive/);
    check('wrong namespace', $sub, "$schema lua_upstream g { x 1; }", qr/is not allowed here/);
    check('scope frozen', $sub, "$schema lua_config x 1; lua_config_schema y { $ctx }", qr/frozen at/);
    check('group freezes declarations', $sub, "lua_upstream app {} $schema", qr/frozen at/);
    check('duplicate definition', $sub, "$schema $schema", qr/duplicate schema/);
    check('separate namespaces', $sub, "$schema lua_config_schema x { context lua_upstream; }", undef);
    check('overlap', $sub, "$schema lua_config_schema x { context $sub lua_upstream; }", qr/duplicate schema/);
    check('scalar rejects duplicate', $sub, "$schema lua_config x 0; lua_config x 0;", qr/duplicate/);
    check('bad literal', $sub, "$schema lua_config x bad;", qr/invalid field/);
    check('dynamic binding', $sub, $field->('argument value size complex;') . ' lua_config x $not_defined_z;', qr/unknown.*variable/);
    check('required context', $sub, 'lua_config_schema x {}', qr/requires context/);
    check('allowed variants', $sub, $field->('variant off {} variant on { option n int required; option log; }') . ' lua_config x on log n=0;', undef);
    check('unknown variant', $sub, $field->('variant on {}') . ' lua_config x off;', qr/invalid arguments/);
    check('nested variants', $sub, $field->('variant on { variant off {} }'), qr/not allowed/);
    check('field and variant', $sub, $field->('argument name string; variant on {}'), qr/mixed field/);
    check('required option', $sub, $field->('option title string required;') . ' lua_config x;', qr/invalid field/);
    check('double option', $sub, $field->('option enabled;') . ' lua_config x enabled enabled;', qr/invalid field/);
    check('invalid tail', $sub, $field->('argument v string rest; option named;'), qr/incompatible/);
    check('enum default', $sub, $field->('option status int enum=301 enum=302 default=303;'), qr/invalid field default/);
    check('number enum duplicates', $sub, $field->('argument n number enum=.5 enum=0.50;'), qr/duplicate enum/);
    check('unit bounds', $sub, $field->('argument n msec min=2s max=1900ms;'), qr/maximum below minimum/);
    check('variable in unused field default', $sub, $field->('option n string complex default=$hostname;'), qr/invalid field default/);
    check('key type', $sub, $field->('key n; argument n sec;'), qr/invalid key/);
    check('nocase int', $sub, $field->('key n nocase; argument n int;'), qr/invalid key/);
    check('integer key normalization', $sub, $field->('key n; argument n int;') . ' lua_config x 0404; lua_config x 404;', qr/duplicate/);
    check('empty string key', $sub, $field->('key name; argument name string;') . ' lua_config x "";', qr/invalid field/);
    check('default record', $sub, $field->('argument n int; default bad;'), qr/invalid field/);
    check('fixed group inheritance', $sub, 'lua_config_schema s { context lua_upstream; match all merge_before; }', qr/requires a parent/);
    check('old init removed', $sub, 'lua_init_config removed v;', qr/unknown directive/);
}
done_testing();
