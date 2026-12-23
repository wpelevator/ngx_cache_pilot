# vi:filetype=perl
#
# Control over a real nginx process for tests that Test::Nginx cannot express.

package Pilot::Server;

use strict;
use warnings;

use Exporter 'import';
use File::Find qw(find);
use File::Path qw(make_path);
use File::Temp qw(tempdir);
use HTTP::Tiny;
use IO::Socket::INET;
use POSIX qw(WNOHANG);
use Test::More;

our @EXPORT = qw($nginx $root slurp spew listener free_port wait_until
    start_nginx stop_nginx reload_nginx req cache_status prime cache_files);

our $nginx = $ENV{TEST_NGINX_BINARY} || 'nginx';
our $root  = tempdir('cache-pilot-XXXXXX', TMPDIR => 1, CLEANUP => 1);
chmod 0755, $root;

my $http = HTTP::Tiny->new(timeout => 30);
my %running;

END {
    local $?;
    stop_nginx($_) for keys %running;
}

sub slurp {
    my ($path) = @_;
    open my $fh, '<:raw', $path or return '';
    local $/;
    return scalar <$fh>;
}

sub spew {
    my ($path, $data) = @_;
    open my $fh, '>:raw', $path or die "$path: $!";
    print {$fh} $data;
    close $fh or die "$path: $!";
}

sub listener {
    my ($port) = @_;
    return IO::Socket::INET->new(LocalAddr => "127.0.0.1:$port", Listen => 5,
        ReuseAddr => 1);
}

# The port is closed again, so the system may offer it a second time.
my %handed_out;

sub free_port {
    while (1) {
        my $socket = listener(0) or die "no free port: $!";
        my $port   = $socket->sockport;
        return $port unless $handed_out{$port}++;
    }
}

# Polls for a condition. The limit only stops a broken build from hanging.
sub wait_until {
    my ($condition) = @_;
    for (1 .. 600) {
        return 1 if $condition->();
        select undef, undef, undef, 0.05;
    }
    return 0;
}

# Workers of a master process run as root, or as nginx's default unprivileged
# user with "unprivileged".
sub write_conf {
    my ($name, $http_block, %opt) = @_;
    my $dir    = "$root/$name";
    my $master = $opt{master} ? 'on' : 'off';
    my $level  = $opt{level} || 'notice';
    my $workers = $opt{workers} || 1;
    my $user   = $opt{master} && $> == 0 && !$opt{unprivileged}
                 ? 'user root;' : '';

    make_path("$dir/logs", "$dir/tmp");
    spew("$dir/nginx.conf", <<"CONF");
$user
daemon off;
master_process $master;
worker_processes $workers;
pid $dir/nginx.pid;
error_log $dir/logs/error.log $level;
events {}
http {
    access_log off;
    client_body_temp_path $dir/tmp/client;
    proxy_temp_path $dir/tmp/proxy;
    fastcgi_temp_path $dir/tmp/fastcgi;
    uwsgi_temp_path $dir/tmp/uwsgi;
    scgi_temp_path $dir/tmp/scgi;
    map \$request_method \$pm { PURGE 1; default 0; }
$http_block
}
CONF
    return $dir;
}

# Returns false when nginx exits instead of listening.
sub start_nginx {
    my ($name, $port, $http_block, %opt) = @_;

    unlink "$root/$name/logs/error.log";
    my $dir = write_conf($name, $http_block, %opt);

    my $pid = fork() // die "fork: $!";
    if (!$pid) {
        exec $nginx, '-p', $dir, '-c', "$dir/nginx.conf"
            or POSIX::_exit(127);
    }
    $running{$name} = $pid;

    my $exited;
    wait_until(sub {
        return 1 if IO::Socket::INET->new(PeerAddr => "127.0.0.1:$port");
        return $exited = waitpid($pid, WNOHANG) == $pid;
    }) or die "nginx ($name) did not start";

    delete $running{$name} if $exited;
    return !$exited;
}

# Reload a master process, returning once the old workers have gone.
sub reload_nginx {
    my ($name, $http_block, %opt) = @_;
    my $log  = "$root/$name/logs/error.log";
    my $gone = () = slurp($log) =~ /worker process \d+ exited/g;

    write_conf($name, $http_block, master => 1, %opt);
    kill 'HUP', $running{$name};
    return wait_until(sub {
        my $now = () = slurp($log) =~ /worker process \d+ exited/g;
        return $now > $gone;
    });
}

sub stop_nginx {
    my ($name) = @_;
    my $pid = delete $running{$name} or return;

    kill 'TERM', $pid;
    waitpid $pid, 0;
}

sub req {
    my ($method, $url, %headers) = @_;
    return $http->request($method, $url, { headers => \%headers });
}

sub cache_status {
    my ($url, %headers) = @_;
    return req('GET', $url, %headers)->{headers}{'x-cache'} // 'none';
}

# Cache a response and confirm that it has been stored.
sub prime {
    my ($url, %headers) = @_;
    cache_status($url, %headers);
    return is(cache_status($url, %headers), 'HIT', "cached $url");
}

sub cache_files {
    my ($dir) = @_;
    my @files;
    find(sub { push @files, $File::Find::name if !-l && -f _ && /^[0-9a-f]{32}$/ }, $dir);
    return @files;
}

1;
