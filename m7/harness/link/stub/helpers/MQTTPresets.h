#pragma once
struct MQTTPresetDef { const char* server_url; };
static const MQTTPresetDef MQTT_PRESETS[] = {{"wss://mqtt.example-analyzer.net:443/mqtt"}};
static const int MQTT_PRESET_COUNT = 1;
