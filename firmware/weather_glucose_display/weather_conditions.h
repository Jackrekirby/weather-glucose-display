#ifndef WEATHER_CONDITIONS_H
#define WEATHER_CONDITIONS_H

// Compact descriptions fit the 128-pixel OLED at the default text size.
inline const char* weatherDescriptionForCode(int code) {
  switch (code) {
    case 0: return "CLEAR";
    case 1: return "MAINLY CLEAR";
    case 2: return "PARTLY CLOUDY";
    case 3: return "OVERCAST";
    case 45: return "FOG";
    case 48: return "RIME FOG";
    case 51: return "LIGHT DRIZZLE";
    case 53: return "MOD DRIZZLE";
    case 55: return "DENSE DRIZZLE";
    case 56: return "LIGHT FRZ DRIZZLE";
    case 57: return "DENSE FRZ DRIZZLE";
    case 61: return "SLIGHT RAIN";
    case 63: return "MOD RAIN";
    case 65: return "HEAVY RAIN";
    case 66: return "LIGHT FRZ RAIN";
    case 67: return "HEAVY FRZ RAIN";
    case 71: return "SLIGHT SNOW";
    case 73: return "MOD SNOW";
    case 75: return "HEAVY SNOW";
    case 77: return "SNOW GRAINS";
    case 80: return "LIGHT SHOWERS";
    case 81: return "MOD SHOWERS";
    case 82: return "VIOLENT SHOWERS";
    case 85: return "LIGHT SNOW SHOWERS";
    case 86: return "HEAVY SNOW SHOWERS";
    case 95: return "THUNDERSTORM";
    case 96: return "THUNDER + LIGHT HAIL";
    case 97: return "HEAVY THUNDERSTORM";
    case 99: return "THUNDER + HEAVY HAIL";
    default: return "UNKNOWN";
  }
}

#endif
