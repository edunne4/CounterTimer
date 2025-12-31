#include <TM1637Display.h>
#include <EEPROM.h>

// Pin definitions
#define CLK_PIN 2
#define DIO_PIN 3
#define BUTTON1_PIN 4
#define BUTTON2_PIN 5

// EEPROM addresses for storing state
#define EEPROM_MODE_ADDR 0
#define EEPROM_COUNTER_ADDR 1        // 4 bytes for uint32_t
#define EEPROM_TIMER_ELAPSED_ADDR 5  // 4 bytes for unsigned long
#define EEPROM_TIMER_RUNNING_ADDR 9  // 1 byte for bool

// Mode definitions
#define MODE_COUNTER 0
#define MODE_TIMER 1

// Colon control values
#define COLON_NONE 0x00
#define COLON_BOTTOM_DOT 0x40  // Bottom dot only (decimal point)
#define COLON_FULL 0x80        // Full colon

// Display object
TM1637Display display(CLK_PIN, DIO_PIN);

// State variables
uint8_t currentMode = MODE_COUNTER;
uint32_t counter = 0;

// Timer variables
unsigned long timerStartMillis = 0;
bool timerRunning = false;
unsigned long totalElapsedMillis = 0;
bool timerDisplayNeedsUpdate = true;  // Force initial display update

// Button state tracking
bool button1LastState = HIGH;
bool button2LastState = HIGH;
unsigned long lastButtonCheck = 0;
unsigned long modeSwitchPressTime = 0;
bool modeSwitchHandled = false;
const unsigned long DEBOUNCE_DELAY = 50;  // Debounce delay in milliseconds
const unsigned long MODE_SWITCH_HOLD_TIME = 100;  // Time both buttons must be held

void setup() {
  // Initialize display
  display.setBrightness(0x0f);
  display.clear();
  
  // Configure button pins as INPUT_PULLUP
  pinMode(BUTTON1_PIN, INPUT_PULLUP);
  pinMode(BUTTON2_PIN, INPUT_PULLUP);
  
  // Load last mode from EEPROM
  currentMode = EEPROM.read(EEPROM_MODE_ADDR);
  if (currentMode > MODE_TIMER) {
    currentMode = MODE_COUNTER;  // Default to counter if invalid value
  }
  
  // Load persisted state based on mode
  if (currentMode == MODE_COUNTER) {
    // Load counter value
    counter = readEEPROMUint32(EEPROM_COUNTER_ADDR);
    displayCounter();
  } else {
    // Load timer state
    totalElapsedMillis = readEEPROMUint32(EEPROM_TIMER_ELAPSED_ADDR);
    timerRunning = EEPROM.read(EEPROM_TIMER_RUNNING_ADDR) != 0;
    // If timer was running when powered off, treat it as paused at that time
    if (timerRunning) {
      timerRunning = false;
      saveTimerState();
    }
    timerDisplayNeedsUpdate = true;  // Force initial display update
    displayTimer();
  }
}

void loop() {
  // Check buttons with debouncing
  checkButtons();
  
  // Handle mode-specific updates
  if (currentMode == MODE_COUNTER) {
    handleCounterMode();
  } else {
    handleTimerMode();
  }
}

void checkButtons() {
  unsigned long currentMillis = millis();
  
  // Only check buttons periodically to avoid noise
  if (currentMillis - lastButtonCheck < DEBOUNCE_DELAY) {
    return;
  }
  lastButtonCheck = currentMillis;
  
  // Read button states (LOW = pressed due to pullup)
  bool btn1 = digitalRead(BUTTON1_PIN) == LOW;
  bool btn2 = digitalRead(BUTTON2_PIN) == LOW;
  
  // Check for both buttons pressed simultaneously (mode switch)
  if (btn1 && btn2) {
    if (modeSwitchPressTime == 0) {
      // Start timing the mode switch press
      modeSwitchPressTime = currentMillis;
      modeSwitchHandled = false;
    } else if (!modeSwitchHandled && 
               (currentMillis - modeSwitchPressTime >= MODE_SWITCH_HOLD_TIME)) {
      // Both buttons held long enough - switch mode
      switchMode();
      modeSwitchHandled = true;
      button1LastState = HIGH;
      button2LastState = HIGH;
      return;
    }
  } else {
    // Reset mode switch timing if buttons released
    modeSwitchPressTime = 0;
    modeSwitchHandled = false;
  }
  
  // Detect button press events (transition from HIGH to LOW)
  // Only process if not in the middle of a mode switch
  if (!modeSwitchHandled) {
    bool btn1JustPressed = btn1 && (button1LastState == HIGH);
    bool btn2JustPressed = btn2 && (button2LastState == HIGH);
    
    button1LastState = btn1 ? LOW : HIGH;
    button2LastState = btn2 ? LOW : HIGH;
    
    // Process single button presses (only if not both pressed)
    if (btn1JustPressed && !btn2) {
      if (currentMode == MODE_COUNTER) {
        resetCounter();
      } else {
        resetTimer();
      }
    }
    
    if (btn2JustPressed && !btn1) {
      if (currentMode == MODE_COUNTER) {
        incrementCounter();
      } else {
        toggleTimer();
      }
    }
  }
}

void switchMode() {
  currentMode = (currentMode == MODE_COUNTER) ? MODE_TIMER : MODE_COUNTER;
  
  // Save mode to EEPROM
  EEPROM.write(EEPROM_MODE_ADDR, currentMode);
  
  // Reset state for new mode (initial state)
  if (currentMode == MODE_COUNTER) {
    counter = 0;
    displayCounter();
  } else {
    resetTimer();  // This already sets timerDisplayNeedsUpdate = true
  }
}

void handleCounterMode() {
  // Display is updated when counter changes
  // No continuous updates needed
}

void handleTimerMode() {
  // Only update display when timer is running
  // When paused, display stays static showing the paused time
  if (timerRunning) {
    displayTimer();
    // Small delay to prevent display flicker
    delay(10);
  }
}

void resetCounter() {
  counter = 0;
  saveCounter();
  displayCounter();
}

void incrementCounter() {
  counter++;
  if (counter > 9999) {
    counter = 0;  // Wrap around at 4 digits
  }
  saveCounter();
  displayCounter();
}

void displayCounter() {
  uint8_t data[] = {
    display.encodeDigit((counter / 1000) % 10),
    display.encodeDigit((counter / 100) % 10),
    display.encodeDigit((counter / 10) % 10),
    display.encodeDigit(counter % 10)
  };
  display.setSegments(data);
}

void resetTimer() {
  timerRunning = false;
  timerStartMillis = 0;
  totalElapsedMillis = 0;
  timerDisplayNeedsUpdate = true;  // Force display update
  saveTimerState();
  displayTimer();
}

void toggleTimer() {
  unsigned long currentMillis = millis();
  
  if (timerRunning) {
    // Pause timer
    timerRunning = false;
    totalElapsedMillis += (currentMillis - timerStartMillis);
    timerDisplayNeedsUpdate = true;  // Force display update to show paused time
    saveTimerState();
  } else {
    // Start/resume timer
    timerRunning = true;
    timerStartMillis = currentMillis;
    timerDisplayNeedsUpdate = true;  // Force display update
    saveTimerState();
  }
}

void displayTimer() {
  unsigned long currentMillis = millis();
  unsigned long elapsedMillis = totalElapsedMillis;
  
  if (timerRunning) {
    elapsedMillis += (currentMillis - timerStartMillis);
    
    // Check for overflow at 100 hours (360,000,000 milliseconds)
    const unsigned long MAX_TIMER_MS = 360000000UL; // 100 hours
    if (elapsedMillis >= MAX_TIMER_MS) {
      // Stop timer at 99:59
      timerRunning = false;
      totalElapsedMillis = 359940000UL; // 99:59:00 in milliseconds
      elapsedMillis = totalElapsedMillis;
      saveTimerState();
    } else {
      // Periodically save timer state while running (every second)
      // Save current elapsed time for persistence
      static unsigned long lastSaveTime = 0;
      if (currentMillis - lastSaveTime >= 1000) {
        saveTimerStateWithElapsed(elapsedMillis);
        lastSaveTime = currentMillis;
      }
    }
  }
  
  // Convert to seconds
  unsigned long totalSeconds = elapsedMillis / 1000;
  unsigned long totalMinutes = totalSeconds / 60;
  unsigned long totalHours = totalMinutes / 60;
  
  // Static variables to track last displayed values (to avoid unnecessary updates)
  static unsigned long lastDisplayedSeconds = 0;
  static unsigned long lastDisplayedCentiseconds = 0;
  
  if (totalSeconds < 60) {
    // Display format: SS:CC (seconds:centiseconds)
    // Update frequently for smooth centisecond display
    unsigned long seconds = totalSeconds;
    unsigned long totalCentiseconds = elapsedMillis / 10;
    unsigned long centiseconds = totalCentiseconds % 100;
    
    // Only update if value changed or forced
    if (timerDisplayNeedsUpdate || seconds != lastDisplayedSeconds || centiseconds != lastDisplayedCentiseconds) {
      uint8_t data[] = {
        display.encodeDigit((seconds / 10) % 10),
        display.encodeDigit(seconds % 10) | COLON_FULL,
        display.encodeDigit((centiseconds / 10) % 10),
        display.encodeDigit(centiseconds % 10)
      };
      display.setSegments(data);
      lastDisplayedSeconds = seconds;
      lastDisplayedCentiseconds = centiseconds;
      timerDisplayNeedsUpdate = false;
    }
  } else if (totalHours < 100) {
    if (totalMinutes < 60) {
      // Display format: MM:SS (minutes:seconds)
      // Only update when seconds change (once per second)
      unsigned long minutes = totalMinutes;
      unsigned long seconds = totalSeconds % 60;
      
      if (timerDisplayNeedsUpdate || seconds != lastDisplayedSeconds) {
        uint8_t data[] = {
          display.encodeDigit((minutes / 10) % 10),
          display.encodeDigit(minutes % 10) | COLON_FULL,
          display.encodeDigit((seconds / 10) % 10),
          display.encodeDigit(seconds % 10)
        };
        display.setSegments(data);
        lastDisplayedSeconds = seconds;
        lastDisplayedCentiseconds = 0; // Reset for other formats
        timerDisplayNeedsUpdate = false;
      }
    } else {
      // Display format: hh:mm (hours:minutes)
      // Only update when minutes change (once per minute)
      unsigned long hours = totalHours;
      unsigned long minutes = totalMinutes % 60;
      
      // Track totalMinutes to detect when minutes change
      static unsigned long lastDisplayedTotalMinutes = 0;
      if (timerDisplayNeedsUpdate || totalMinutes != lastDisplayedTotalMinutes) {
        uint8_t data[] = {
          display.encodeDigit((hours / 10) % 10),
          display.encodeDigit(hours % 10) | COLON_FULL,
          display.encodeDigit((minutes / 10) % 10),
          display.encodeDigit(minutes % 10)
        };
        display.setSegments(data);
        lastDisplayedTotalMinutes = totalMinutes;
        timerDisplayNeedsUpdate = false;
      }
    }
  } else {
    // Overflow: display 99:59
    if (timerDisplayNeedsUpdate) {
      uint8_t data[] = {
        display.encodeDigit(9),
        display.encodeDigit(9) | COLON_FULL,
        display.encodeDigit(5),
        display.encodeDigit(9)
      };
      display.setSegments(data);
      timerDisplayNeedsUpdate = false;
    }
  }
}

// EEPROM helper functions
void writeEEPROMUint32(int address, uint32_t value) {
  for (int i = 0; i < 4; i++) {
    EEPROM.write(address + i, (value >> (i * 8)) & 0xFF);
  }
}

uint32_t readEEPROMUint32(int address) {
  uint32_t value = 0;
  for (int i = 0; i < 4; i++) {
    value |= ((uint32_t)EEPROM.read(address + i)) << (i * 8);
  }
  return value;
}

void saveCounter() {
  writeEEPROMUint32(EEPROM_COUNTER_ADDR, counter);
}

void saveTimerState() {
  writeEEPROMUint32(EEPROM_TIMER_ELAPSED_ADDR, totalElapsedMillis);
  EEPROM.write(EEPROM_TIMER_RUNNING_ADDR, timerRunning ? 1 : 0);
}

void saveTimerStateWithElapsed(unsigned long elapsedMillis) {
  // Save the current elapsed time (for when timer is running)
  writeEEPROMUint32(EEPROM_TIMER_ELAPSED_ADDR, elapsedMillis);
  EEPROM.write(EEPROM_TIMER_RUNNING_ADDR, timerRunning ? 1 : 0);
}
