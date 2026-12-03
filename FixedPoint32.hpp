#pragma once
// Barebones fixed-point decimal representation. We avoid using float incase the arduino model does not have an FPU
class FixedPoint32 {
private:
  uint32_t value = 0;
public:
  static constexpr uint32_t FRAC_BITS = 16;
  static constexpr uint32_t FRAC_MASK = 0x0000FFFF;
  static constexpr uint32_t WHOLE_BITS = 16;
  static constexpr uint32_t WHOLE_MASK = 0xFFFF0000;
  // Creates a number from a raw value
  FixedPoint32(uint32_t rawValue ) : value(rawValue) {}
  //Creates a number from whole and fractional decimal. DecimalNum shouldn't be bigger than 100!
  FixedPoint32(uint16_t wholeNum, uint8_t decimalNum ) {
    uint16_t fractionalPart = map(decimalNum, 0, 100, 0x0, 0xFFFF);
    // copy whole number into value
    value | (uint32_t(wholeNum) << FRAC_BITS);
    // copy fractional number into value
    value | fractionalPart;
  }

  FixedPoint32 operator+(FixedPoint32 other) {
    return FixedPoint32 {other.value + value };
  }
  FixedPoint32 operator+(uint16_t other) {
    return (value >> FRAC_BITS);
  }
  FixedPoint32 operator*(uint16_t other) {
    return FixedPoint32{value * other};
  }
  uint16_t GetTruncatedInt() const {
    return uint16_t(value >> FRAC_BITS);
  }

  void printString(char* buffer, int bufSize) {
    uint16_t wholePart = value & WHOLE_MASK
    uint16_t fractionalPart = value & FRAC_MASK;
    uint16_t fractionalDecimal = map(fractionalPart, 0x0, 0xFFFF, 0, 100);
    snprintf(buffer, bufSize, "%d.%d",wholePart, fractionalDecimal);
  }

};