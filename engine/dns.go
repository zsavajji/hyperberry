package main

import (
	"context"
	"net"
	"sync/atomic"
)

// systemResolver is libsocket's getaddrinfo (netdns=cgo): the network's own DNS servers.
var systemResolver = net.DefaultResolver

var cloudflareResolver = &net.Resolver{PreferGo: true, Dial: func(ctx context.Context, network, _ string) (net.Conn, error) {
	var d net.Dialer
	return d.DialContext(ctx, network, [...]string{"1.1.1.1:53", "1.0.0.1:53"}[cloudflareNext.Add(1)%2])
}}

var cloudflareNext atomic.Uint32

// useCloudflareDNS switches every lookup in the engine: they all dial with the default resolver.
// ponytail: a plain pointer swap a lookup can race (a word on ARMv7: old or new resolver). Thread a
// resolver through each http.Client if the race detector ever matters.
func useCloudflareDNS(on bool) {
	if on {
		net.DefaultResolver = cloudflareResolver
	} else {
		net.DefaultResolver = systemResolver
	}
}
