#pragma once
#include "Arduino.h"
typedef int nvs_handle_t;
typedef int esp_err_t;
#define ESP_OK 0
#define NVS_READONLY 0
#define NVS_READWRITE 1
extern std::string g_nvs;
inline int nvs_open(const char*, int, int* h) { *h = 1; return 0; }
inline void nvs_close(int) {}
inline int nvs_commit(int) { return 0; }
inline int nvs_erase_all(int) { g_nvs.clear(); return 0; }
inline int nvs_get_blob(int, const char*, void* out, size_t* len) {
  if (g_nvs.empty()) return 1;
  memcpy(out, g_nvs.data(), g_nvs.size());
  *len = g_nvs.size();
  return 0;
}
inline int nvs_set_blob(int, const char*, const void* in, size_t len) { g_nvs.assign((const char*)in, len); return 0; }
