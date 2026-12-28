#include "display_log.h"
#include <freertos/semphr.h>
#include "display_defaults.h"

#ifndef DISPLAY_LOG_LEVEL
#define DISPLAY_LOG_LEVEL 1
#endif

static StaticSemaphore_t logMutexStorage;
static SemaphoreHandle_t logMutex = nullptr;

void setupLogging() {
  logMutex = xSemaphoreCreateMutexStatic(&logMutexStorage);
}

static void appendQuoted(String& line, const char* text) {
  line += '"';
  if (text) {
    for (const char* p = text; *p; ++p) {
      switch (*p) {
        case '"': line += "\\\""; break;
        case '\\': line += "\\\\"; break;
        case '\n': line += "\\n"; break;
        case '\r': line += "\\r"; break;
        case '\t': line += "\\t"; break;
        default: line += (unsigned char)*p < 32 ? '?' : *p; break;
      }
    }
  }
  line += '"';
}

void displayLog(LogLevel level, const char* component, const char* event,
                std::initializer_list<LogField> fields) {
  if ((int)level < DISPLAY_LOG_LEVEL) return;
  const char* levels[] = {"debug", "info", "warn", "error"};
  String line;
  line.reserve(180);
  line = "uptime_ms=";
  line += String(millis());
  line += " level=";
  line += levels[(int)level];
  line += " component=";
  line += component;
  line += " event=";
  line += event;
  for (const LogField& field : fields) {
    line += ' ';
    line += field.key;
    line += '=';
    char buffer[48];
    switch (field.kind) {
      case LogField::Text: appendQuoted(line, field.text); break;
      case LogField::Signed:
        snprintf(buffer, sizeof(buffer), "%lld", field.signedValue); line += buffer; break;
      case LogField::Unsigned:
        snprintf(buffer, sizeof(buffer), "%llu", field.unsignedValue); line += buffer; break;
      case LogField::Decimal:
        snprintf(buffer, sizeof(buffer), "%.3f", field.decimalValue); line += buffer; break;
      case LogField::Boolean: line += field.signedValue ? "true" : "false"; break;
    }
  }
  if (logMutex) xSemaphoreTake(logMutex, portMAX_DELAY);
  Serial.println(line);
  if (logMutex) xSemaphoreGive(logMutex);
}
