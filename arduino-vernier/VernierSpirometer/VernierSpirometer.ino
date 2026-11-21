#include <Arduino.h>

// SparkFun Vernier shield. D10/D11 select the port's ID pins.
#ifndef VERNIER_ANALOG_PORT
#define VERNIER_ANALOG_PORT 2
#endif
static_assert(VERNIER_ANALOG_PORT == 1 || VERNIER_ANALOG_PORT == 2, "Select Analog 1 or Analog 2");
constexpr uint8_t flowPin = VERNIER_ANALOG_PORT == 2 ? A2 : A0;
constexpr uint8_t otherFlowPin = VERNIER_ANALOG_PORT == 2 ? A0 : A2;
constexpr uint8_t muxLsb = 10;
constexpr uint8_t muxMsb = 11;
constexpr uint32_t samplePeriodUs = 10000;
constexpr uint8_t zeroSamples = 100;
constexpr float voltsPerCount = 5.0f / 1023.0f;
constexpr float flowPerVolt = 7.8f;

enum ZeroState : uint8_t { NeedsZero, Zeroing, Ready, UnstableZero };
ZeroState zeroState = NeedsZero;
float zeroAdc = 0.0f;
float zeroSum = 0.0f;
float zeroMin = 0.0f;
float zeroMax = 0.0f;
uint8_t zeroCount = 0;
uint32_t nextSampleUs;
uint32_t lastSampleUs;
uint32_t sequence = 0;
float previousFlow = 0.0f;
float volumeLiters = 0.0f;
bool havePreviousFlow = false;

void resetVolume() {
  volumeLiters = 0.0f;
  havePreviousFlow = false;
}

int readDiagnosticPin(uint8_t pin) {
  analogRead(pin);
  return analogRead(pin);
}

void reportAnalogInputs() {
  const int input = readDiagnosticPin(flowPin);
  pinMode(flowPin, INPUT_PULLUP);
  delay(3);
  const int withPullup = readDiagnosticPin(flowPin);
  pinMode(flowPin, INPUT);

  Serial.print(F("SPR_DIAG,"));
  Serial.print(input);
  Serial.print(',');
  Serial.print(withPullup);
  const uint8_t diagnosticPins[] = {otherFlowPin, A1, A3, A4, A5};
  for (uint8_t pin : diagnosticPins) {
    Serial.print(',');
    Serial.print(readDiagnosticPin(pin));
  }
  Serial.println();
}

void setup() {
  pinMode(muxLsb, OUTPUT);
  pinMode(muxMsb, OUTPUT);
  digitalWrite(muxLsb, VERNIER_ANALOG_PORT == 2 ? HIGH : LOW);
  digitalWrite(muxMsb, LOW);
  analogReference(DEFAULT);
  Serial.begin(115200);
  nextSampleUs = micros();
}

void loop() {
  while (Serial.available()) {
    const int command = Serial.read();
    if (command == 'z') {
      zeroState = Zeroing;
      zeroCount = 0;
      zeroSum = 0.0f;
      resetVolume();
    } else if (command == 'r' && zeroState == Ready) {
      resetVolume();
    } else if (command == 'd' && zeroState != Ready && zeroState != Zeroing) {
      reportAnalogInputs();
    }
  }

  const uint32_t sampleUs = micros();
  if (static_cast<int32_t>(sampleUs - nextSampleUs) < 0) return;
  nextSampleUs += samplePeriodUs;
  if (static_cast<int32_t>(sampleUs - nextSampleUs) >= 0) {
    nextSampleUs = sampleUs + samplePeriodUs;
  }

  uint16_t adcSum = 0;
  for (uint8_t i = 0; i < 4; ++i) adcSum += analogRead(flowPin);
  const float adc = adcSum * 0.25f;
  if (zeroState == Zeroing) {
    if (zeroCount == 0) zeroMin = zeroMax = adc;
    if (adc < zeroMin) zeroMin = adc;
    if (adc > zeroMax) zeroMax = adc;
    zeroSum += adc;
    if (++zeroCount == zeroSamples) {
      zeroAdc = zeroSum / zeroSamples;
      const float zeroVolts = zeroAdc * voltsPerCount;
      zeroState = zeroMax - zeroMin <= 8.0f && zeroVolts >= 1.6f && zeroVolts <= 2.9f
        ? Ready : UnstableZero;
    }
  }

  float flow = 0.0f;
  if (zeroState == Ready) {
    // The no-flow reading replaces the nominal factory intercept.
    flow = (adc - zeroAdc) * voltsPerCount * flowPerVolt;
    const uint32_t deltaUs = sampleUs - lastSampleUs;
    if (havePreviousFlow && deltaUs <= 3 * samplePeriodUs) {
      volumeLiters += (previousFlow + flow) * 0.5f * (deltaUs * 0.000001f);
    }
    previousFlow = flow;
    havePreviousFlow = true;
  }
  lastSampleUs = sampleUs;

  // Tagged line: sequence, device microseconds, volts, L/s, L, zero state.
  Serial.print(F("SPR,"));
  Serial.print(sequence++);
  Serial.print(',');
  Serial.print(sampleUs);
  Serial.print(',');
  Serial.print(adc * voltsPerCount, 4);
  Serial.print(',');
  Serial.print(flow, 4);
  Serial.print(',');
  Serial.print(volumeLiters, 5);
  Serial.print(',');
  Serial.println(static_cast<uint8_t>(zeroState));
}
