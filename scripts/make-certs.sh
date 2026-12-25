#!/usr/bin/env bash
# Local CA and the simulator's server certificate, in the gitignored .local/certs.
set -euo pipefail
cd "$(dirname "$0")/.."
export MSYS_NO_PATHCONV=1
mkdir -p .local/certs
cd .local/certs
[ -f simulator.pem ] && exit 0
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 -subj "/CN=ceg local CA" \
  -addext "keyUsage=critical,keyCertSign,cRLSign" -keyout ca.key -out ca.pem 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -subj "/CN=simulator" \
  -keyout simulator.key -out simulator.csr 2>/dev/null
printf 'subjectAltName=DNS:simulator,DNS:simulator.ceg.internal,DNS:localhost\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n' > san.ext
openssl x509 -req -in simulator.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 30 -extfile san.ext \
  -out simulator.pem 2>/dev/null
chmod 644 simulator.key  # read by the non-root container user through the bind mount
rm -f simulator.csr san.ext
echo "certificates written to .local/certs"
