#ifndef HOSTTEST_SECRETS_H_
#define HOSTTEST_SECRETS_H_
// Dummy credentials so app_config.h compiles under the host tests. The real
// build uses main/secrets.h (git-ignored). Never put real secrets here.
#define WIFI_SSID "test"
#define WIFI_PASSWORD "test"
#define MQTT_BROKER_URI "mqtts://test"
#define MQTT_USERNAME "test"
#define MQTT_PASSWORD "test"
#endif  // HOSTTEST_SECRETS_H_
