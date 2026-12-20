#!/bin/sh
# Makes the certificates check.sh's TLS servers use, in DIR (made fresh
# each run, so no key is ever committed):
#   ca.der       the test CA, for nethost -a
#   rsa.pem      NAME (and auth.NAME, for modsrv's proxy login), RSA,
#                signed by the CA (key + chain)
#   ec.pem       NAME, P-256 ECDSA, signed by the CA
#   wrong.pem    example.com, signed by the CA
#   self.pem     NAME, self-signed
# NAME is localhost unless given (the emulator test uses a name its
# Hosts file maps to the host). All are valid from now for 30 days.
#   claude/hosttest/mkcerts.sh DIR [NAME]
set -e
D=$1
N=${2:-localhost}
[ -n "$D" ] || { echo "usage: mkcerts.sh DIR [NAME]" >&2; exit 2; }
mkdir -p "$D"
cd "$D"
q() { "$@" 2>/dev/null; }

q openssl req -x509 -newkey rsa:2048 -nodes -keyout cakey.key -out ca.crt \
	-days 30 -subj "/CN=NetScorch test CA" \
	-addext "basicConstraints=critical,CA:TRUE" \
	-addext "keyUsage=critical,keyCertSign,cRLSign"
openssl x509 -in ca.crt -outform DER -out ca.der

# leaf NAME KEYOPTS DNSNAME [MORE-SANS]
leaf() {
	q openssl req -new -newkey "$2" -nodes -keyout "$1.key" -out "$1.csr" \
		-subj "/CN=$3"
	printf 'subjectAltName=DNS:%s%s\nbasicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\n' \
		"$3" "$4" >"$1.ext"
	q openssl x509 -req -in "$1.csr" -CA ca.crt -CAkey cakey.key \
		-CAcreateserial -days 30 -extfile "$1.ext" -out "$1.crt"
	cat "$1.key" "$1.crt" ca.crt >"$1.pem"
}
leaf rsa rsa:2048 "$N" ",DNS:auth.$N"
q openssl ecparam -name prime256v1 -out p256.par
leaf ec ec:p256.par "$N"
leaf wrong rsa:2048 example.com

q openssl req -x509 -newkey rsa:2048 -nodes -keyout self.key -out self.crt \
	-days 30 -subj "/CN=$N" -addext "subjectAltName=DNS:$N"
cat self.key self.crt >self.pem
