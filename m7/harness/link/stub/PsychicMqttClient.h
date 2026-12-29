#pragma once
#include <Arduino.h>
#include <atomic>
// Sending takes time on the real client (it waits for the socket), so publish() gives the other task room to run.
class PsychicMqttClient {
  char* buf = new char[64]();
  std::atomic<bool> up{false};
public:
  static std::atomic<int> live, sent;
  PsychicMqttClient() { live++; }
  ~PsychicMqttClient() { delete[] buf; live--; }
  void setServer(const char*) {}
  void setCredentials(const char*, const char*) {}
  void setClientId(const char*) {}
  void setCleanSession(bool) {}
  void setKeepAlive(int) {}
  template <class F> void onTopic(const char*, int, F) {}
  void connect() { up = true; }
  void disconnect() { up = false; }
  bool connected() { return up; }
  int publish(const char*, int, bool, const char* d, int n) {
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    memcpy(buf, d, n < 63 ? (size_t)n : 63);
    sent++;
    return 0;
  }
};
