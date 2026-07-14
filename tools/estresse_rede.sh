#!/usr/bin/env bash
#
# estresse_rede.sh - Gera trafego/congestionamento na rede WiFi para a ESP32
# (em modo SNIFFER_WIFI) MOSTRAR efeito REAL nas metricas.
#
# O QUE FAZ (e o que NAO faz):
#   (1) VARREDURA da sub-rede: pinga cada host -> cada dispositivo responde (ARP
#       + reply) -> MUITOS MACs aparecem na lista de dispositivos do sniffer.
#   (2) FLOOD de broadcast: muitos quadros no canal -> sobe quadros/s e
#       CONGESTIONA -> COLISOES -> erros de FCS REAIS (corrupcao no ar).
#   NAO "injeta FCS ruim sob demanda": o FCS e' calculado em hardware pelo radio,
#   entao todo quadro transmitido sai com FCS valido. Erros de FCS vem de
#   corrupcao no ar (colisao/interferencia) -- que o congestionamento provoca.
#
# IMPORTANTE: rode numa maquina Linux ASSOCIADA a MESMA rede WiFi (mesmo AP/canal)
# da ESP32. Para o flood ser intenso, rode com sudo.
#
# Uso:  ./estresse_rede.sh [octeto] [duracao_s]
#   ./estresse_rede.sh 0       # rede 192.168.0.x (cabo/TP-Link), 30 s
#   ./estresse_rede.sh 1 60    # rede 192.168.1.x (WiFi), 60 s
#   ./estresse_rede.sh         # auto-detecta a sub-rede, 30 s
# (tambem aceita prefixo completo: ./estresse_rede.sh 10.0.5)
set -u

# 1o arg: terceiro octeto (0,1,...) da rede 192.168.X.x, OU prefixo completo.
OCT="${1:-}"
DUR="${2:-30}"

IFACE="$(ip route get 1.1.1.1 2>/dev/null | awk '{for(i=1;i<=NF;i++) if($i=="dev"){print $(i+1); exit}}')"
[ -z "${IFACE:-}" ] && IFACE="$(ip -o link show up 2>/dev/null | awk -F': ' '$2!="lo"{print $2; exit}')"

if [ -z "$OCT" ]; then
  CIDR="$(ip -o -f inet addr show "$IFACE" 2>/dev/null | awk '{print $4; exit}')"
  PREFIX="$(echo "${CIDR:-192.168.1.0}" | cut -d/ -f1 | cut -d. -f1-3)"
elif echo "$OCT" | grep -q '\.'; then
  PREFIX="$OCT"                 # prefixo completo informado
else
  PREFIX="192.168.${OCT}"       # so o octeto informado
fi
BCAST="${PREFIX}.255"

echo "Interface=$IFACE  sub-rede=${PREFIX}.0/24  broadcast=$BCAST  duracao=${DUR}s"
echo "(a ESP32 deve estar em SNIFFER_WIFI, na MESMA rede)"

# (1) Varredura: cada host responde -> popula a lista de dispositivos.
echo "[1] Varredura da sub-rede (popula a lista de devices)..."
for i in $(seq 1 254); do
  ping -c1 -W1 "${PREFIX}.${i}" >/dev/null 2>&1 &
done

# (2) Flood de broadcast LIMITADO pela duracao: '-w DUR' = deadline em segundos,
# entao o ping ENCERRA SOZINHO apos DUR (sem loop infinito; sem orfaos).
echo "[2] Flood de broadcast por ~${DUR}s (use sudo p/ intensidade maxima; encerra sozinho)..."
( ping -b -f -w "$DUR" -s 1400 "$BCAST" >/dev/null 2>&1 \
    || ping -b -w "$DUR" -i 0.2 -s 1400 "$BCAST" >/dev/null 2>&1 ) &

# arping opcional (mais ARP no ar), tambem limitado pela duracao.
if command -v arping >/dev/null 2>&1; then
  ( arping -b -w "$DUR" -I "$IFACE" "${PREFIX}.1" >/dev/null 2>&1 ) &
fi

# Espera os fluxos (todos limitados por DUR) terminarem.
wait
echo "Fim. No dashboard: quadros/s e dispositivos subiram; com congestionamento,"
echo "a taxa de erro de FCS aumenta e o LED azul pisca."
