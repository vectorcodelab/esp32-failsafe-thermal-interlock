#include <math.h>

// Pin definitions
constexpr int PIN_TEMP_ADC = 34;   // ADC1_CH6 (input-only, 12-bit: 0-4095)
constexpr int PIN_RELAY    = 26;   // Active-HIGH (NPN module): HIGH = LOAD ON, LOW = FAIL-SAFE TRIP
constexpr int PIN_WARN_LED = 25;   // Amber pre-warning LED (active-HIGH when 50 C <= temp < 60 C)

// NTC Thermistor parameters (Wokwi default 10k NTC)
constexpr float NTC_BETA      = 3950.0f;
constexpr float ADC_MAX       = 4095.0f;
constexpr int   ADC_FAULT_LOW = 10;
constexpr int   ADC_FAULT_HI  = 4085;

// Thresholds (Celsius)
constexpr float TEMP_WARN_C   = 50.0f;  // Pre-warning LED ON at or above 50.0 C (while running)
constexpr float TEMP_TRIP_C   = 60.0f;  // Trip OFF at or above 60.0 C
constexpr float TEMP_RESET_C  = 45.0f;  // Reset ON only at or below 45.0 C

// Logging interval
constexpr unsigned long LOG_INTERVAL_MS = 1000;

enum class InterlockState {
  RUN,
  WARNING,
  TRIPPED_OVERTEMP,
  TRIPPED_SENSOR_FAULT
};

InterlockState currentState = InterlockState::RUN;
unsigned long lastLogMs = 0;

void applyOutputs(InterlockState s) {
  bool energize = (s == InterlockState::RUN || s == InterlockState::WARNING);
  bool warnOn   = (s == InterlockState::WARNING);
  digitalWrite(PIN_RELAY, energize ? HIGH : LOW);
  digitalWrite(PIN_WARN_LED, warnOn ? HIGH : LOW);
}

bool readTemperatureC(float &outCelsius) {
  int raw = analogRead(PIN_TEMP_ADC);
  if (raw <= ADC_FAULT_LOW || raw >= ADC_FAULT_HI) {
    return false;  // Open-circuit or short-circuit sensor fault
  }
  float ratio = (ADC_MAX / static_cast<float>(raw)) - 1.0f;
  outCelsius = 1.0f / (logf(1.0f / ratio) / NTC_BETA + 1.0f / 298.15f) - 273.15f;
  return true;
}

const char* stateToString(InterlockState s) {
  switch (s) {
    case InterlockState::RUN:                  return "RUN (LOAD ON)";
    case InterlockState::WARNING:              return "WARNING (>= 50 C, LOAD ON)";
    case InterlockState::TRIPPED_OVERTEMP:     return "TRIPPED - OVERTEMP";
    case InterlockState::TRIPPED_SENSOR_FAULT: return "TRIPPED - SENSOR FAULT";
  }
  return "UNKNOWN";
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  pinMode(PIN_RELAY, OUTPUT);
  pinMode(PIN_WARN_LED, OUTPUT);

  // Start in safe state, then evaluate sensor before energizing load
  digitalWrite(PIN_RELAY, LOW);
  digitalWrite(PIN_WARN_LED, LOW);

  Serial.println("====================================================");
  Serial.println(" ESP32 Fail-Safe Thermal Hysteresis Interlock");
  Serial.printf(" Pre-Warning: >= %.1f C | Trip: >= %.1f C | Reset: <= %.1f C\n",
                TEMP_WARN_C, TEMP_TRIP_C, TEMP_RESET_C);
  Serial.println(" Fail-safe mode: De-energize-to-trip (Relay LOW = SAFE)");
  Serial.println("====================================================");

  float tempC = 0.0f;
  if (!readTemperatureC(tempC)) {
    currentState = InterlockState::TRIPPED_SENSOR_FAULT;
  } else if (tempC >= TEMP_TRIP_C) {
    currentState = InterlockState::TRIPPED_OVERTEMP;
  } else if (tempC >= TEMP_WARN_C) {
    currentState = InterlockState::WARNING;
  } else {
    currentState = InterlockState::RUN;
  }

  applyOutputs(currentState);
  Serial.printf("[BOOT] Temp %.1f C -> State: %s\n", tempC, stateToString(currentState));
}

void loop() {
  unsigned long sampleStartUs = micros();
  float tempC = 0.0f;
  bool sensorOk = readTemperatureC(tempC);

  InterlockState nextState = currentState;

  if (!sensorOk) {
    nextState = InterlockState::TRIPPED_SENSOR_FAULT;
  } else if (currentState == InterlockState::RUN || currentState == InterlockState::WARNING) {
    if (tempC >= TEMP_TRIP_C) {
      nextState = InterlockState::TRIPPED_OVERTEMP;
    } else if (tempC >= TEMP_WARN_C) {
      nextState = InterlockState::WARNING;
    } else {
      nextState = InterlockState::RUN;
    }
  } else {
    // Currently tripped: require temperature to drop to or below reset threshold
    if (tempC <= TEMP_RESET_C) {
      nextState = InterlockState::RUN;
    }
  }

  if (nextState != currentState) {
    applyOutputs(nextState);
    unsigned long latencyUs = micros() - sampleStartUs;
    currentState = nextState;

    Serial.printf(">>> STATE CHANGE at t=%.2fs | Temp: %.1f C | New State: %s | Reaction Latency: %lu us\n",
                  millis() / 1000.0f,
                  sensorOk ? tempC : -999.0f,
                  stateToString(currentState),
                  latencyUs);
  }

  unsigned long nowMs = millis();
  if (nowMs - lastLogMs >= LOG_INTERVAL_MS) {
    lastLogMs = nowMs;
    if (sensorOk) {
      Serial.printf("[t=%.1fs] Temp: %.1f C | State: %s\n",
                    nowMs / 1000.0f, tempC, stateToString(currentState));
    } else {
      Serial.printf("[t=%.1fs] Temp: FAULT | State: %s\n",
                    nowMs / 1000.0f, stateToString(currentState));
    }
  }

  delay(50);  // 20 Hz control loop
}
