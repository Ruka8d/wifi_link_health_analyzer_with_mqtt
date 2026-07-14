#!/usr/bin/env python3
"""Publicador de pacotes sinteticos para exercitar o dashboard.

Conecta no mesmo broker MQTT do firmware (HiveMQ Cloud, TLS) e publica no
topico /rt_monitor documentos JSON com EXATAMENTE o mesmo formato gerado por
MqttPublisherPublishStats() no firmware. Serve para testar o dashboard sem a
ESP32, e para forcar cenarios dificeis de reproduzir no ar:

  - errors : taxa de erro de FCS sobe acima do limiar (LED azul / card vermelho)
  - ip     : expoe momentaneamente um par de IPs origem->destino
  - devices: varios MACs distintos, contagem de dispositivos subindo
  - drops  : rajada que enche a fila (dropped_records sobe)
  - cycle  : percorre todos os cenarios acima em sequencia (padrao)

Uso:
  pip install paho-mqtt
  python tools/dashboard_test_publisher.py                # cenario 'cycle'
  python tools/dashboard_test_publisher.py --scenario errors
  python tools/dashboard_test_publisher.py --once         # publica 1 mensagem
  python tools/dashboard_test_publisher.py --host outro.broker --port 8883

As credenciais default batem com app_config.h / dashboard/index.html; podem ser
sobrescritas por --user/--password ou pelas variaveis de ambiente
MQTT_USER / MQTT_PASSWORD.
"""

import argparse
import json
import os
import random
import ssl
import sys
import time

try:
    import paho.mqtt.client as mqtt
except ImportError:
    sys.exit("Falta a dependencia paho-mqtt. Instale com: pip install paho-mqtt")

# --- Defaults (espelham app_config.h / dashboard) -------------------------
DEFAULT_HOST = os.environ.get("MQTT_HOST", "YOUR-INSTANCE.s1.eu.hivemq.cloud")
DEFAULT_PORT = 8883  # MQTT over TLS (mqtts)
DEFAULT_USER = os.environ.get("MQTT_USER", "")
DEFAULT_PASSWORD = os.environ.get("MQTT_PASSWORD", "")
DEFAULT_TOPIC = "/rt_monitor"
DEFAULT_DEVICE_ID = "esp32_rt_01"
PERIOD_S = 0.2  # 5 msg/s, igual ao PERIOD_MQTT_MS do firmware
DEVICE_LIST_SIZE = 5  # igual ao firmware


class StatsModel:
    """Mantem contadores cumulativos coerentes entre publicacoes."""

    def __init__(self, mode):
        self.mode = mode
        self.t0 = time.time()
        self.total = 0
        self.mgmt = 0
        self.ctrl = 0
        self.data = 0
        self.fcs = 0
        self.dropped = 0
        self.devices = {}  # mac -> {frames, rssi, src_ip, dst_ip}
        self.last_mac = "02:00:00:00:00:00"
        self.last_src_ip = "-"
        self.last_dst_ip = "-"

    def _random_mac(self):
        return "02:00:00:%02x:%02x:%02x" % (
            random.randint(0, 255), random.randint(0, 255), random.randint(0, 255))

    def step(self, *, fcs_rate=0.03, expose_ip=False, n_devices=6,
             drop_burst=False, fps=80.0):
        """Avanca um ciclo de aquisicao, aplicando o cenario pedido."""
        new_frames = max(1, int(round(fps * PERIOD_S)))
        for _ in range(new_frames):
            self.total += 1
            roll = random.random()
            if roll < 0.70:
                self.mgmt += 1
            elif roll < 0.72:
                self.ctrl += 1
            else:
                self.data += 1
            if random.random() < fcs_rate:
                self.fcs += 1

        # Populacao de dispositivos (limitada a 32) com dados por device.
        while len(self.devices) < min(n_devices, 32):
            self.devices[self._random_mac()] = {
                "frames": 0, "rssi": -60, "src_ip": "-", "dst_ip": "-"}
        macs = list(self.devices)
        self.last_mac = random.choice(macs) if macs else self._random_mac()
        for mac in random.sample(macs, min(len(macs), 3)):
            self.devices[mac]["frames"] += random.randint(1, 5)
            self.devices[mac]["rssi"] = -45 - random.randint(0, 40)

        if expose_ip:
            self.last_src_ip = "192.168.1.%d" % random.randint(20, 200)
            self.last_dst_ip = random.choice(["8.8.8.8", "1.1.1.1", "192.168.1.1"])
            self.devices[self.last_mac]["src_ip"] = self.last_src_ip
            self.devices[self.last_mac]["dst_ip"] = self.last_dst_ip
        else:
            self.last_src_ip = "-"
            self.last_dst_ip = "-"

        if drop_burst:
            self.dropped += random.randint(3, 12)

        rssi_avg = -65 + random.uniform(-3, 3)
        snr_avg = 28 + random.uniform(-4, 4)
        fcs_pct = (100.0 * self.fcs / self.total) if self.total else 0.0
        return {
            "device_id": DEFAULT_DEVICE_ID,
            "mode": self.mode,
            "timestamp_s": round(time.time() - self.t0, 3),
            "node": {
                "wifi_mac": "c0:49:ef:f8:fc:c4",
                "wifi_ip": "192.168.1.5",
                "eth_mac": "c0:49:ef:f8:fc:c7",
                "eth_connected": self.mode == "SNIFFER_ETH",
            },
            "metrics": {
                "total_frames": self.total,
                "frames_per_sec": round(fps + random.uniform(-3, 3), 2),
                "mgmt_frames": self.mgmt,
                "ctrl_frames": self.ctrl,
                "data_frames": self.data,
                "fcs_errors": self.fcs,
                "fcs_error_rate_percent": round(fcs_pct, 2),
                "dropped_records": self.dropped,
                "rssi_min": -99,
                "rssi_avg": round(rssi_avg, 2),
                "rssi_max": -22,
                "snr_min": -6,
                "snr_avg": round(snr_avg, 2),
                "snr_max": 73,
                "noise_floor_avg": round(rssi_avg - snr_avg, 2),
                "avg_frame_len": round(300 + random.uniform(-20, 20), 2),
                "channel": 1,
                "unique_devices": len(self.devices),
                "last_tx_mac": self.last_mac,
                "last_src_ip": self.last_src_ip,
                "last_dst_ip": self.last_dst_ip,
                "devices": [
                    {"mac": mac, "frames": info["frames"], "rssi": info["rssi"],
                     "src_ip": info["src_ip"], "dst_ip": info["dst_ip"]}
                    for mac, info in list(self.devices.items())[:DEVICE_LIST_SIZE]
                ],
            },
        }


# Cada fase: (nome, duracao_s, kwargs para StatsModel.step)
CYCLE_PHASES = [
    ("normal",        8, dict(fcs_rate=0.03, n_devices=6)),
    ("erros de FCS", 10, dict(fcs_rate=0.25, n_devices=8)),
    ("expondo IP",    8, dict(fcs_rate=0.03, n_devices=10, expose_ip=True)),
    ("muitos devices", 8, dict(fcs_rate=0.04, n_devices=32)),
    ("rajada/drops",  8, dict(fcs_rate=0.08, n_devices=12, drop_burst=True)),
]

SCENARIOS = {
    "normal":  dict(fcs_rate=0.03, n_devices=6),
    "errors":  dict(fcs_rate=0.25, n_devices=8),
    "ip":      dict(fcs_rate=0.03, n_devices=10, expose_ip=True),
    "devices": dict(fcs_rate=0.04, n_devices=32),
    "drops":   dict(fcs_rate=0.08, n_devices=12, drop_burst=True),
}


def make_client(args):
    client = mqtt.Client(client_id="test_pub_" + str(random.randint(0, 1 << 30)))
    client.username_pw_set(args.user, args.password)
    if not args.no_tls:
        client.tls_set(cert_reqs=ssl.CERT_REQUIRED)  # usa CAs do sistema
    client.connect(args.host, args.port, keepalive=30)
    client.loop_start()
    return client


def publish(client, topic, doc, verbose):
    payload = json.dumps(doc, separators=(",", ":"))
    client.publish(topic, payload, qos=1)
    if verbose:
        mt = doc["metrics"]
        print("tx mode=%s total=%d fcs=%.1f%% dev=%d ip=%s" % (
            doc["mode"], mt["total_frames"], mt["fcs_error_rate_percent"],
            mt["unique_devices"], mt["last_src_ip"]))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default=DEFAULT_HOST)
    ap.add_argument("--port", type=int, default=DEFAULT_PORT)
    ap.add_argument("--user", default=DEFAULT_USER)
    ap.add_argument("--password", default=DEFAULT_PASSWORD)
    ap.add_argument("--topic", default=DEFAULT_TOPIC)
    ap.add_argument("--mode", default="SNIFFER_WIFI",
                    help="campo 'mode' do JSON (ex.: SIMULADOR, SNIFFER_WIFI, SNIFFER_ETH)")
    ap.add_argument("--scenario", choices=list(SCENARIOS) + ["cycle"], default="cycle")
    ap.add_argument("--interval", type=float, default=PERIOD_S, help="segundos entre mensagens")
    ap.add_argument("--once", action="store_true", help="publica uma mensagem e sai")
    ap.add_argument("--no-tls", action="store_true", help="conecta sem TLS (porta 1883)")
    ap.add_argument("-q", "--quiet", action="store_true")
    args = ap.parse_args()

    model = StatsModel(args.mode)
    print("Conectando em %s:%d (topico %s)..." % (args.host, args.port, args.topic))
    client = make_client(args)
    print("Conectado. Publicando (Ctrl+C para parar).")

    try:
        if args.once:
            kwargs = SCENARIOS.get(args.scenario, SCENARIOS["normal"])
            publish(client, args.topic, model.step(**kwargs), not args.quiet)
            return

        if args.scenario != "cycle":
            kwargs = SCENARIOS[args.scenario]
            while True:
                publish(client, args.topic, model.step(**kwargs), not args.quiet)
                time.sleep(args.interval)

        # cycle: percorre as fases em loop
        while True:
            for name, dur, kwargs in CYCLE_PHASES:
                if not args.quiet:
                    print("== fase: %s (%ds) ==" % (name, dur))
                t_end = time.time() + dur
                while time.time() < t_end:
                    publish(client, args.topic, model.step(**kwargs), not args.quiet)
                    time.sleep(args.interval)
    except KeyboardInterrupt:
        print("\nEncerrando.")
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
