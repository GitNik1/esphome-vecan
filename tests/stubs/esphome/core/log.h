#pragma once
template<typename... Args> inline void test_log_ignore(Args &&...) {}
#define ESP_LOGCONFIG(...) test_log_ignore(__VA_ARGS__)
#define ESP_LOGE(...) test_log_ignore(__VA_ARGS__)
#define ESP_LOGW(...) test_log_ignore(__VA_ARGS__)
#define ESP_LOGI(...) test_log_ignore(__VA_ARGS__)
#define ESP_LOGD(...) test_log_ignore(__VA_ARGS__)
#define ESP_LOGV(...) test_log_ignore(__VA_ARGS__)
#define LOG_SENSOR(...)
#define LOG_BINARY_SENSOR(...)
#define LOG_TEXT_SENSOR(...)
#define LOG_SWITCH(...)
#define LOG_NUMBER(...)
#define YESNO(x) ((x) ? "YES" : "NO")
