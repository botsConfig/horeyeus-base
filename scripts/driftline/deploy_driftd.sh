#!/usr/bin/env bash
# Puts the Driftline hosting service (driftd: hosted chat servers + the IP-hiding relay) on a VM.
# Made for the Oracle Cloud Always Free VM (Ubuntu or Oracle Linux, ARM or x86), works on any
# systemd Linux with a public IP. Run it again to update driftd; the secret and data are kept.
#
#   deploy_driftd.sh <ssh-user>@<public-ip> [ssh options...]
#
# Before: open these in the cloud firewall (OCI: VCN -> Security List -> Ingress rules):
#   UDP 7000 (relay), UDP 20000-20999 (hosted chat servers), UDP 31000-32999 (PC servers via relay),
#   TCP 8080 (control API: only the horeyeus.com worker calls it; requests are HMAC-signed).
# After: it prints the three worker settings to set, then the site must be deployed.
set -euo pipefail
TARGET="${1:?usage: deploy_driftd.sh <user>@<public-ip> [ssh options]}"; shift
SSH=(ssh -o StrictHostKeyChecking=accept-new "$@" "$TARGET")
IP="${TARGET#*@}"
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
UDP="$HERE/goweb/udpchat"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT

case "$("${SSH[@]}" uname -m)" in
  aarch64|arm64) ARCH=arm64 ;;
  x86_64|amd64) ARCH=amd64 ;;
  *) echo "unsupported CPU" >&2; exit 1 ;;
esac
echo "== building driftd (linux/$ARCH) and the chat app"
(cd "$UDP" && CGO_ENABLED=0 GOOS=linux GOARCH=$ARCH go build -buildvcs=false -trimpath -ldflags="-s -w" -o "$WORK/driftd" ./cmd/driftd)
(cd "$UDP" && GOOS=js GOARCH=wasm go build -buildvcs=false -trimpath -ldflags="-s -w" -o "$WORK/app.wasm" ./cmd/app)

cat > "$WORK/driftd.service" <<UNIT
[Unit]
Description=Driftline hosting (chat servers + relay)
After=network-online.target
Wants=network-online.target

[Service]
User=driftd
ExecStart=/usr/local/bin/driftd -public-host $IP -data /var/lib/driftd -app /usr/local/share/driftd/app.wasm -secret-file /etc/driftd/secret
Restart=always
RestartSec=3
LimitNOFILE=65536
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
ReadWritePaths=/var/lib/driftd

[Install]
WantedBy=multi-user.target
UNIT

cat > "$WORK/install.sh" <<'REMOTE'
set -euo pipefail
id driftd >/dev/null 2>&1 || useradd --system --home /var/lib/driftd --shell /usr/sbin/nologin driftd
install -d -o driftd -g driftd -m 700 /var/lib/driftd
install -d -m 755 /usr/local/share/driftd /etc/driftd
install -m 755 /tmp/driftd-up/driftd /usr/local/bin/driftd
install -m 644 /tmp/driftd-up/app.wasm /usr/local/share/driftd/app.wasm
if [ ! -s /etc/driftd/secret ]; then head -c 32 /dev/urandom | base64 | tr -d '\n=' > /etc/driftd/secret; fi
chown root:driftd /etc/driftd/secret; chmod 640 /etc/driftd/secret
install -m 644 /tmp/driftd-up/driftd.service /etc/systemd/system/driftd.service
# OS firewall: Oracle's Ubuntu images end INPUT with a REJECT rule, Oracle Linux runs firewalld.
if command -v firewall-cmd >/dev/null && firewall-cmd --state >/dev/null 2>&1; then
  for p in 7000/udp 20000-20999/udp 31000-32999/udp 8080/tcp; do firewall-cmd -q --permanent --add-port=$p; done
  firewall-cmd -q --reload
elif command -v iptables >/dev/null; then
  add() { iptables -C INPUT "$@" 2>/dev/null || iptables -I INPUT 1 "$@"; }
  add -p udp --dport 7000 -j ACCEPT
  add -p udp --dport 20000:20999 -j ACCEPT
  add -p udp --dport 31000:32999 -j ACCEPT
  add -p tcp --dport 8080 -j ACCEPT
  if command -v netfilter-persistent >/dev/null; then netfilter-persistent save >/dev/null
  elif [ -d /etc/iptables ]; then iptables-save > /etc/iptables/rules.v4; fi
fi
# QUIC likes big UDP buffers.
printf 'net.core.rmem_max=7500000\nnet.core.wmem_max=7500000\n' > /etc/sysctl.d/90-driftd.conf
sysctl -q --system || true
systemctl daemon-reload
systemctl enable -q driftd
systemctl restart driftd
sleep 2
systemctl is-active driftd
REMOTE

echo "== uploading"
"${SSH[@]}" 'rm -rf /tmp/driftd-up && mkdir -p /tmp/driftd-up'
scp -q -o StrictHostKeyChecking=accept-new "$@" "$WORK/driftd" "$WORK/app.wasm" "$WORK/driftd.service" "$WORK/install.sh" "$TARGET:/tmp/driftd-up/"
echo "== installing (sudo on the VM)"
"${SSH[@]}" 'sudo bash /tmp/driftd-up/install.sh && rm -rf /tmp/driftd-up'

echo "== checking from here"
if curl -s -m 5 -o /dev/null -w '%{http_code}' "http://$IP:8080/" | grep -qE '^[1-5][0-9][0-9]$'; then
  echo "control API reachable on $IP:8080"
else
  echo "WARNING: $IP:8080 does not answer: open TCP 8080 (and the UDP ranges) in the cloud firewall" >&2
fi
cat <<NEXT

driftd runs on $IP. To switch on hosted servers and the relay on horeyeus.com, in ~/.cache/horeyeus-dlcheck/site:
  ssh $TARGET sudo cat /etc/driftd/secret | npx wrangler secret put DRIFTD_SECRET
  echo "http://$IP:8080" | npx wrangler secret put DRIFTD_URL
  and set the var DRIFTLINE_RELAY = "$IP:7000" (wrangler.jsonc "vars"), then deploy the site.
NEXT
