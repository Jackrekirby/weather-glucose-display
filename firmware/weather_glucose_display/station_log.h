#ifndef STATION_LOG_H
#define STATION_LOG_H

#include <Arduino.h>
#include <initializer_list>

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

struct LogField {
  const char* key;
  enum Kind { Text, Signed, Unsigned, Decimal, Boolean } kind;
  const char* text;
  long long signedValue;
  unsigned long long unsignedValue;
  double decimalValue;
};

inline LogField logField(const char* key, const char* value) {
  return {key, LogField::Text, value, 0, 0, 0};
}
// The String must remain alive until stationLog returns.
inline LogField logField(const char* key, const String& value) {
  return logField(key, value.c_str());
}
inline LogField logField(const char* key, bool value) {
  return {key, LogField::Boolean, nullptr, value, 0, 0};
}
inline LogField logField(const char* key, int value) {
  return {key, LogField::Signed, nullptr, value, 0, 0};
}
inline LogField logField(const char* key, long value) {
  return {key, LogField::Signed, nullptr, value, 0, 0};
}
inline LogField logField(const char* key, unsigned int value) {
  return {key, LogField::Unsigned, nullptr, 0, value, 0};
}
inline LogField logField(const char* key, unsigned long value) {
  return {key, LogField::Unsigned, nullptr, 0, value, 0};
}
inline LogField logField(const char* key, double value) {
  return {key, LogField::Decimal, nullptr, 0, 0, value};
}

void setupLogging();
void stationLog(LogLevel level, const char* component, const char* event,
                std::initializer_list<LogField> fields);

#define ST_LOG_DEBUG(component, event, ...) stationLog(LogLevel::Debug, component, event, {__VA_ARGS__})
#define ST_LOG_INFO(component, event, ...)  stationLog(LogLevel::Info, component, event, {__VA_ARGS__})
#define ST_LOG_WARN(component, event, ...)  stationLog(LogLevel::Warn, component, event, {__VA_ARGS__})
#define ST_LOG_ERROR(component, event, ...) stationLog(LogLevel::Error, component, event, {__VA_ARGS__})
#endif
