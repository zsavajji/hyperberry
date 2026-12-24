// The engine carries Mozilla's roots and uses them rather than the phone's own store: every phone trusts
// the same set. They age with golang.org/x/crypto:
// bump it with hypermeow.

//go:debug x509usefallbackroots=1

package main

import (
	"os"

	_ "golang.org/x/crypto/x509roots/fallback"
)

// crypto/x509 reads the system's certificates before it sets them aside for ours. BB10 links /etc/openssl/certs to
// its certificate manager's stores, 4 s to read on the Classic, all of it in the first connection after a start.
func init() {
	os.Setenv("SSL_CERT_FILE", os.DevNull)
	os.Setenv("SSL_CERT_DIR", os.DevNull)
}
