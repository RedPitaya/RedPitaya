// Program for the Red Pitaya eMMC QSPI add-on extension board
//
// Author:   Red Pitaya d.o.o.
// Version:  1.2
// Date:     23.12.2026
//
// Changes in 1.2 (compared to 1.1):
//  - I2C: only one reply is pending at a time (the latest command wins). HW and FW version replies
//    use their own headers (0xE3C0 / 0xE3C1). See I2C_protocol_v1r2.md for the full protocol.
//  - I2C: state-change commands are rejected (E3_NOK) while Red Pitaya is off (PWR_OFF, PWR_RST, PWR_FAIL).
//  - Verbose output goes to the USB CDC serial port (CN4, the same USB connection used for DFU upload).
//    UART output (PA2/PA3) is optional - see VERBOSE_UART_ENABLE. If the sketch is built without
//    USB CDC support, it still builds and runs, just without USB output.
//  - I2C interrupt handlers no longer print. Messages are queued and printed from loop().
//  - The reboot counter is cleared after Red Pitaya has run for PWR_ON_STABLE_TIME, so only
//    consecutive failures lead to PWR_FAIL.
//  - With the watchdog disabled over I2C, PWR_UP now continues to PWR_ON after BOOT_TIME.
//  - PWR_ON is driven to "off" at the very start of setup(), to avoid a power glitch at start-up.
//  - The P-ON button and the CN2 PWR_ON_CN input are debounced.
//  - Firmware version reported over I2C is 1.2.
//

#include <PeripheralPins.h>
#include <Wire.h>

// STM32L412K8T6 pinout
// Pins not described here are not connected on the E3 board
// For full pinout see the datasheet https://www.st.com/en/microcontrollers-microprocessors/stm32l412k8.html

/* REDEFINE DEFAULT PINMAP */
const PinMap PinMap_I2C_SDA[] = {
  { PB_4, I2C3, STM_PIN_DATA(STM_MODE_AF_OD, GPIO_NOPULL, GPIO_AF4_I2C3) },
  { PB_7, I2C1, STM_PIN_DATA(STM_MODE_AF_OD, GPIO_NOPULL, GPIO_AF4_I2C1) },
  { NC, NP, 0 }
};

const PinMap PinMap_I2C_SCL[] = {
  { PA_7, I2C3, STM_PIN_DATA(STM_MODE_AF_OD, GPIO_NOPULL, GPIO_AF4_I2C3) },
  { PB_6, I2C1, STM_PIN_DATA(STM_MODE_AF_OD, GPIO_NOPULL, GPIO_AF4_I2C1) },
  { NC, NP, 0 }
};

const PinMap PinMap_UART_TX[] = {
  { PA_2, USART2, STM_PIN_DATA(STM_MODE_AF_PP, GPIO_PULLUP, GPIO_AF7_USART2) },
  { NC, NP, 0 }
};

const PinMap PinMap_UART_RX[] = {
  { PA_3, USART2, STM_PIN_DATA(STM_MODE_AF_PP, GPIO_PULLUP, GPIO_AF7_USART2) },
  { NC, NP, 0 }
};

const PinMap PinMap_USB[] = {
  { PA_11, USB, STM_PIN_DATA(STM_MODE_AF_PP, GPIO_NOPULL, GPIO_AF10_USB_FS) },  // USB_DM
  { PA_12, USB, STM_PIN_DATA(STM_MODE_AF_PP, GPIO_NOPULL, GPIO_AF10_USB_FS) },  // USB_DP
  { NC, NP, 0 }
};

/* PIN DEFINITIONS */
#define PWR_ON_CN_PIN (PA0)    // Power On signal from CN2 connector (active low)
#define PWR_ON_PB_PIN (PA1)    // P-ON button (active low)
#define UART_TX_PIN (PA2)      // UART (NC) - Shares the bus with I2C1
#define UART_RX_PIN (PA3)      // Populate R17, R18, R3 and R4 to connect to DIO12_N, DIO12_P
#define E3_WDT_KICK_PIN (PA4)  // Watchdog kick from Red Pitaya (E3 pin 4)
#define E3_SHDN_PIN (PA5)      // Shutdown request to Red Pitaya (E3 pin 2) - HIGH = shut down
#define PS_POR_PIN (PA6)       // Red Pitaya PS Power-On reset (E3 pin 3) - Read only
#define PWR_ON_PIN (PB1)       // Red Pitaya power control (E3 pin 5) - inverted: LOW = RP on, HIGH = RP off
#define LED_RED_PIN (PA8)      // Red LED (active low)
#define LED_GREEN_PIN (PA9)    // Green LED (active low)
#define USB_N_PIN (PA11)
#define USB_P_PIN (PA12)
#define UC_SWDIO_PIN (PA13)  // ST-LINK SWD communication (CN7)
#define UC_SWCLK_PIN (PA14)
#define I2C0_SCL_PIN (PB6)  // I2C0 bus connected to Red Pitaya I2C
#define I2C0_SDA_PIN (PB7)
#define I2C1_SCL_PIN (PA7)  // I2C1 (NC) - Shares the bus with UART
#define I2C1_SDA_PIN (PB4)  // Populate R3 and R4 to connect to DIO12_N, DIO12_P

/* TIMINGS (ms) */
#define RP_WDT_BOOT_TIME 10000     // Time after power-up before the watchdog kick is checked
#define BTN_PWR_UP_TIME 500        // P-ON hold time for power on (and for arming power down in PWR_ON)
#define BOOT_TIME 30000            // Red Pitaya boot time (PWR_UP to PWR_ON)
#define PWR_DOWN_TIME 20000        // Max time allowed for a safe shutdown
#define PWR_RST_TIME 5000          // Reset state time (Red Pitaya off before the next boot attempt)
#define PWR_OFF_TIME 4000          // P-ON hold time for forced power off
#define PWR_ON_STABLE_TIME 60000   // Time in PWR_ON after which the reboot counter is cleared
#define BTN_DEBOUNCE_TIME 20       // P-ON / CN2 input must be stable this long to be accepted

#define PWR_CHECK_TIME 8000  // Time after power-up before PS_POR is checked
#define WDT_MAX_TIME 5000    // Max watchdog inactive time
#define BLINK_TIME 1000      // Normal blink time

/* Additional Constants for Better Code Readability */
#define LED_FAST_BLINK_DIVISOR 4     // Divider for fast LED blink (4x faster)
#define LED_SLOW_BLINK_MULTIPLIER 2  // Multiplier for slow LED blink (2x slower)
#define PWR_OFF_FLASH_ON_TIME 250    // LED on time during power off flash
#define PWR_OFF_FLASH_OFF_TIME 9500  // LED off time during power off flash
#define MAX_REBOOT_COUNT 3           // Maximum number of consecutive reboots before failure
#define I2C_BUFFER_SIZE 4            // Standard I2C message size
#define HW_VERSION_REQ_CMD 0xFC      // Request hardware version
#define VERSION_REQ_CMD 0xFD         // Request firmware version
#define TOGGLE_WATCHDOG 0xFE         // Toggle watchdog disable flag (default false)
#define VERBOSE_TOGGLE_CMD 0xFF      // Command to toggle verbose output

/* E3 ID and hardware ID */
#define E3_ID_HEX 0xE3AD0000        // General HWID for E3 boards (command header and status reply header)
#define E3_ERR_ID_HEX 0xE3330000    // Acknowledge/error reply header
#define E3_HWVER_ID_HEX 0xE3C00000  // HW version reply header - distinct from status/error so the host can't misread it
#define E3_FWVER_ID_HEX 0xE3C10000  // FW version reply header - distinct from status/error so the host can't misread it
#define HW_ID 0x01                  // E3 Add-on hardware ID/revision number - QSPI eMMC board
#define FW_VERSION_MAJOR 0x01       // Firmware version major
#define FW_VERSION_MINOR 0x02       // Firmware version minor
#define I2C_ADDR 0x10               // 7-bit I2C address
/* REGISTER DEFINES */
// Not implemented
// #define EMMC_REG      0x00000000   // Booting from EMMC
// #define I2C1_nUART    0x00000000   // Select I2C1 or UART (on the bus)

/* VERBOSE OUTPUT */
// Verbose messages go to the USB CDC serial port on CN4 ("Serial").
// This needs Tools -> USB support -> "CDC (generic 'Serial' supersede U(S)ART)" (recommended for every
// upload method). With any other USB support setting the firmware still builds and works normally,
// but without USB output (a compiler warning is shown).
// Set VERBOSE_UART_ENABLE to 1 to also send them to the UART on PA2/PA3
// (needs R17, R18, R3 and R4 populated to reach the DIO12 pins).
#define VERBOSE_UART_ENABLE 0
#define VERBOSE_BAUD 115200  // UART baud rate (ignored by USB CDC)

#if defined(USBCON) && defined(USBD_USE_CDC)
#define VERBOSE_USB_ENABLE 1
#else
#define VERBOSE_USB_ENABLE 0
#warning "USB CDC is not enabled - verbose output over USB is disabled. Select Tools -> USB support -> CDC (generic 'Serial' supersede U(S)ART) to enable it."
#endif

// UART and I2C startup
#if VERBOSE_UART_ENABLE
Uart SerialUART1(UART_RX_PIN, UART_TX_PIN);
#endif
TwoWire Wire0(I2C0_SDA_PIN, I2C0_SCL_PIN);  // I2C 0
// TwoWire Wire1(I2C1_SDA_PIN, I2C1_SCL_PIN);     // I2C 1


/* Global Variables */
enum RP_State : uint8_t {
  PWR_OFF,
  PWR_UP,
  PWR_ON,
  PWR_DWN,
  PWR_DWN_RST,
  PWR_RST,
  PWR_FAIL
};
volatile RP_State RP_PWR_state;     // Current state (read by the I2C interrupt handler)
volatile RP_State RP_E3_I2C_state;  // State requested over I2C

enum E3_Err : uint8_t {
  E3_OK,
  E3_NOK,
  E3_ERR
};
volatile E3_Err RP_E3_ERR;

enum {
  BTN_PE,  // Positive (rising) edge  = P-ON released (inputs are active low)
  BTN_NE   // Negative (falling) edge = P-ON pressed
};

bool first = true;              // First time in a state
bool pwr_dwn_blink = false;     // Fast LED blink flag
bool wdt_start = false;         // Watchdog check flag
volatile bool wdt_disable = false;  // Watchdog disable flag (changed from the I2C interrupt handler)
bool pwr_check_start = false;   // Power check flag
bool pwr_on_stable = false;     // Reboot counter already cleared in this PWR_ON period

unsigned long shut_down_timer = 0;
unsigned long pwr_on_timer = 0;
unsigned long pwr_on_stable_timer = 0;

volatile bool i2c_state_change = false;  // State change over I2C

// Only one response can ever be pending: the most recently received command determines the
// next reply, matching the host tool's one-write-then-one-read usage and avoiding stale/ambiguous replies.
enum I2C_RespType : uint8_t {
  I2C_RESP_STATUS,      // Default: current power state (0xE3AD... header)
  I2C_RESP_ERROR,       // Ack/error code for the last state-change/toggle command (0xE333... header)
  I2C_RESP_HW_VERSION,  // Hardware version (0xE3C0... header)
  I2C_RESP_FW_VERSION   // Firmware version (0xE3C1... header)
};
volatile I2C_RespType i2c_pending_response = I2C_RESP_STATUS;
volatile bool verb_out = true;  // Enable verbose output (USB CDC, optionally UART)

/* Verbose output stream: USB CDC (when enabled in Tools -> USB support), plus the UART when VERBOSE_UART_ENABLE is 1.
   Only call it from loop(), never from interrupt handlers. When no terminal has the USB port
   open, USB output is dropped without blocking. */
class LogOutput : public Print {
public:
  size_t write(uint8_t c) override {
    return write(&c, 1);
  }
  size_t write(const uint8_t *buffer, size_t size) override {
#if VERBOSE_USB_ENABLE
    Serial.write(buffer, size);
#endif
#if VERBOSE_UART_ENABLE
    SerialUART1.write(buffer, size);
#endif
    return size;
  }
};
LogOutput LogOut;


/* ### Verbose log queue ###
   The I2C handlers run in interrupt context and must return quickly, so they never print.
   They push short events into this queue and loop() prints them with log_flush().
   Single producer (I2C interrupt) / single consumer (loop): log_head is written only by the
   interrupt handlers, log_tail only by loop(). */
enum LogEvent : uint8_t {
  LOG_I2C_RX,         // data[0..3] = first 4 received bytes
  LOG_I2C_BAD_SIZE,   // data[0]    = number of received bytes
  LOG_I2C_TX_STATUS,  // data[0..3] = reply sent
  LOG_I2C_TX_ERROR,
  LOG_I2C_TX_HW_VER,
  LOG_I2C_TX_FW_VER,
  LOG_I2C_CMD         // data[0] = command, data[1] = result (E3_Err), data[2] = new flag value for toggles
};

#define LOG_QUEUE_SIZE 16  // Must be a power of 2
volatile uint8_t log_event[LOG_QUEUE_SIZE];
volatile uint8_t log_data[LOG_QUEUE_SIZE][I2C_BUFFER_SIZE];
volatile uint8_t log_head = 0;
volatile uint8_t log_tail = 0;

void log_push(uint8_t event, const uint8_t *data, uint8_t len) {
  // Called from the I2C interrupt handlers only
  if (!verb_out) {
    return;
  }
  uint8_t head = log_head;
  uint8_t next = (head + 1) & (LOG_QUEUE_SIZE - 1);
  if (next == log_tail) {
    return;  // Queue full - drop the message
  }
  log_event[head] = event;
  for (uint8_t i = 0; i < I2C_BUFFER_SIZE; i++) {
    log_data[head][i] = (i < len) ? data[i] : 0;
  }
  log_head = next;  // Publish the entry last
}

const char *state_name(uint8_t state) {
  switch (state) {
    case PWR_OFF: return "PWR_OFF";
    case PWR_UP: return "PWR_UP";
    case PWR_ON: return "PWR_ON";
    case PWR_DWN: return "PWR_DWN";
    case PWR_DWN_RST: return "PWR_DWN_RST";
    case PWR_RST: return "PWR_RST";
    case PWR_FAIL: return "PWR_FAIL";
    default: return "?";
  }
}

void print_hex_bytes(const volatile uint8_t *data, uint8_t len) {
  for (uint8_t i = 0; i < len; i++) {
    uint8_t b = data[i];
    if (b < 0x10) {
      LogOut.print('0');
    }
    LogOut.print(b, HEX);
    if (i < len - 1) {
      LogOut.print(' ');
    }
  }
  LogOut.println();
}

void log_print_cmd(uint8_t cmd, uint8_t result, uint8_t value) {
  switch (cmd) {
    case PWR_UP:
    case PWR_ON:
    case PWR_DWN:
    case PWR_DWN_RST:
      if (result == E3_OK) {
        LogOut.print("I2C switch ");
      } else {
        LogOut.print("I2C rejected (RP off) ");
      }
      LogOut.println(state_name(cmd));
      return;

    case HW_VERSION_REQ_CMD:
      LogOut.println("I2C HW version req");
      return;

    case VERSION_REQ_CMD:
      LogOut.println("I2C FW version req");
      return;

    case TOGGLE_WATCHDOG:
      LogOut.println(value ? "Watchdog disabled" : "Watchdog enabled");
      return;

    case VERBOSE_TOGGLE_CMD:
      LogOut.println("I2C verbose enabled");
      return;

    default:
      if (result == E3_ERR) {
        LogOut.print("I2C invalid state 0x");
        LogOut.println(cmd, HEX);
      } else {
        LogOut.print("I2C cant switch state ");
        LogOut.println(state_name(cmd));
      }
      return;
  }
}

void log_flush() {
  // Print queued I2C messages - called from loop()
  while (log_tail != log_head) {
    uint8_t tail = log_tail;
    const volatile uint8_t *d = log_data[tail];

    switch (log_event[tail]) {
      case LOG_I2C_RX:
        LogOut.print("I2C0 rx ");
        print_hex_bytes(d, I2C_BUFFER_SIZE);
        break;
      case LOG_I2C_BAD_SIZE:
        LogOut.print("I2C invalid size ");
        LogOut.println(d[0]);
        break;
      case LOG_I2C_TX_STATUS:
        LogOut.print("I2C0 tx status ");
        print_hex_bytes(d, I2C_BUFFER_SIZE);
        break;
      case LOG_I2C_TX_ERROR:
        LogOut.print("I2C0 tx ack ");
        print_hex_bytes(d, I2C_BUFFER_SIZE);
        break;
      case LOG_I2C_TX_HW_VER:
        LogOut.print("I2C0 tx HW ver ");
        print_hex_bytes(d, I2C_BUFFER_SIZE);
        break;
      case LOG_I2C_TX_FW_VER:
        LogOut.print("I2C0 tx FW ver ");
        print_hex_bytes(d, I2C_BUFFER_SIZE);
        break;
      case LOG_I2C_CMD:
        log_print_cmd(d[0], d[1], d[2]);
        break;
      default:
        break;
    }

    log_tail = (tail + 1) & (LOG_QUEUE_SIZE - 1);
  }
}


/* ### LED functions ### */

void LED_blink(int led, unsigned int led_interval_ms, bool reset) {
  // Checks the system time and toggles LED state if the specified amount of time has passed
  static bool green_led_state = false;
  static bool red_led_state = false;
  static unsigned long led_time_old = millis();
  unsigned long led_time = millis();

  // Reset interval, clear state, turn off LEDs
  if (reset) {
    led_time_old = millis();
    green_led_state = false;
    red_led_state = false;
    LED_off(LED_RED_PIN);
    LED_off(LED_GREEN_PIN);
  } else {
    // Check time interval
    if (led_time - led_time_old >= led_interval_ms / 2) {
      led_time_old = led_time;
      // Toggle the correct LED
      if (led == LED_RED_PIN) {
        if (red_led_state) {
          LED_on(led);
        } else {
          LED_off(led);
        }
        red_led_state = !red_led_state;
      } else {
        if (green_led_state) {
          LED_on(led);
        } else {
          LED_off(led);
        }
        green_led_state = !green_led_state;
      }
    }
  }
  return;
}

void LED_pwrOff_flash(bool reset) {
  /* Flash LED once every 10 seconds */
  static bool red_led_state = false;
  static unsigned long red_led_time_old = millis();
  static bool flash = false;
  unsigned long red_led_time = millis();

  if (reset) {
    red_led_state = false;
    red_led_time_old = millis();
    flash = false;
  } else {
    // Check state
    if (flash) {
      // Flash LED once
      if (red_led_time - red_led_time_old >= PWR_OFF_FLASH_ON_TIME) {
        red_led_time_old = red_led_time;

        // Flash LED
        if (red_led_state) {
          LED_on(LED_RED_PIN);
        } else {
          LED_off(LED_RED_PIN);
          flash = false;  // After one flash change state
        }
        red_led_state = !red_led_state;
      }
    } else {
      // LED OFF time
      if (red_led_time - red_led_time_old >= PWR_OFF_FLASH_OFF_TIME) {
        red_led_time_old = red_led_time;
        flash = true;
      }
    }
  }
  return;
}

void LED_on(int led) {
  // Turn LED on - negative logic
  digitalWrite(led, LOW);
  return;
}

void LED_off(int led) {
  // Turn LED off - negative logic
  digitalWrite(led, HIGH);
  return;
}


/* ### Pin interaction ### */

int pin_read(int pin) {
  // Read state of specified pin
  return digitalRead(pin);
}

/* P-ON inputs (button and CN2). Both are active low and are debounced in PON_update(). */
int pon_button_level = HIGH;  // Debounced levels
int pon_conn_level = HIGH;
int pon_button_prev = HIGH;   // Levels at the previous PON_check() call (edge detection)
int pon_conn_prev = HIGH;

void PON_init() {
  // Start from the current input levels, so an input that is already low at start-up is not seen as a press
  pon_button_level = pin_read(PWR_ON_PB_PIN);
  pon_conn_level = pin_read(PWR_ON_CN_PIN);
  pon_button_prev = pon_button_level;
  pon_conn_prev = pon_conn_level;
}

void PON_update() {
  // Call once per loop(): a new input level is accepted only after it has been stable for BTN_DEBOUNCE_TIME
  static int btn_raw_old = HIGH;
  static int conn_raw_old = HIGH;
  static unsigned long btn_change_time = 0;
  static unsigned long conn_change_time = 0;
  unsigned long now = millis();
  int btn_raw = pin_read(PWR_ON_PB_PIN);
  int conn_raw = pin_read(PWR_ON_CN_PIN);

  if (btn_raw != btn_raw_old) {
    btn_raw_old = btn_raw;
    btn_change_time = now;
  } else if (now - btn_change_time >= BTN_DEBOUNCE_TIME) {
    pon_button_level = btn_raw;
  }

  if (conn_raw != conn_raw_old) {
    conn_raw_old = conn_raw;
    conn_change_time = now;
  } else if (now - conn_change_time >= BTN_DEBOUNCE_TIME) {
    pon_conn_level = conn_raw;
  }
}

bool PON_check(int edge) {
  // Detect an edge on the debounced P-ON inputs since the previous call
  //   BTN_NE (falling edge, HIGH -> LOW) = P-ON pressed
  //   BTN_PE (rising edge,  LOW -> HIGH) = P-ON released
  bool detected = false;

  if (edge == BTN_PE) {
    detected = (pon_button_prev == LOW && pon_button_level == HIGH) || (pon_conn_prev == LOW && pon_conn_level == HIGH);
  } else {
    detected = (pon_button_prev == HIGH && pon_button_level == LOW) || (pon_conn_prev == HIGH && pon_conn_level == LOW);
  }

  pon_button_prev = pon_button_level;
  pon_conn_prev = pon_conn_level;
  return detected;
}

bool PON_state() {
  // P-ON currently pressed (button or CN2) - negative logic
  return (pon_button_level == LOW) || (pon_conn_level == LOW);
}

/* ### Power and Watchdog ### */
// PWR_ON_PIN is inverted on the QSPI eMMC board before it reaches the E3 PWR_ON pin:
//   PWR_ON_PIN LOW  -> E3 PWR_ON high -> Red Pitaya on
//   PWR_ON_PIN HIGH -> E3 PWR_ON low  -> Red Pitaya off
// E3_SHDN_PIN HIGH requests a safe shutdown, LOW keeps Red Pitaya running.

void RP_poweroff() {
  // Disable power on Red Pitaya

  digitalWrite(PWR_ON_PIN, HIGH);
  digitalWrite(E3_SHDN_PIN, LOW);

  return;
}

void RP_powerup() {
  // Enable power on Red Pitaya

  digitalWrite(PWR_ON_PIN, LOW);
  digitalWrite(E3_SHDN_PIN, LOW);

  return;
}

void RP_shutdown() {
  // Send shutdown signal to Red Pitaya (power stays on)

  digitalWrite(PWR_ON_PIN, LOW);
  digitalWrite(E3_SHDN_PIN, HIGH);

  return;
}


int RP_reboot_cnt(bool reset, bool check) {
  // Count reboots
  static int rst_num = 0;

  if (reset) {
    rst_num = 0;
  } else {
    if (!check) {
      rst_num++;  // Count number of reboots
    }
  }

  return rst_num;
}

int RP_WDTKickCheck(bool check_wdt, bool wdt_off, bool reset) {
  // Check the watchdog kick from Red Pitaya (the pin should toggle several times per second)
  // Returns 1 if the pin has not changed for WDT_MAX_TIME
  static int wdt_state_old = 0;
  int wdt_state_new = pin_read(E3_WDT_KICK_PIN);
  static unsigned long time_old = millis();
  unsigned long time_new = millis();

  if (reset || wdt_off) {
    wdt_state_old = 0;
    time_old = millis();  // Reset timer to prevent state change issues
  } else {
    // Watchdog pin active
    if (wdt_state_old != wdt_state_new) {
      time_old = time_new;
    }
    wdt_state_old = wdt_state_new;
    // If watchdog pin is not active start Red Pitaya reset procedure
    if ((time_new - time_old >= WDT_MAX_TIME) && check_wdt) {  // Check only if wdt checking is enabled
      return 1;
    }
  }
  return 0;
}

bool RP_PSCheck() {
  // Check power supply state (PS_POR high = Red Pitaya PS out of reset)
  return pin_read(PS_POR_PIN) == HIGH;
}

bool RP_power_on_off(bool reset) {
  // Check P-ON press and return whether a power state change is necessary
  //  - PWR_OFF / PWR_FAIL: held for BTN_PWR_UP_TIME -> change state (power on / leave PWR_FAIL)
  //  - PWR_ON: held for BTN_PWR_UP_TIME and released -> safe power down (pwr_dwn_blink is set)
  //  - Any state: held for PWR_OFF_TIME -> forced power off
  static bool start_check = false;
  static unsigned long first_press_time = 0;
  unsigned long press_time = 0;

  if (reset) {
    start_check = false;
    pwr_dwn_blink = false;
    first_press_time = 0;
  } else {
    if (!start_check) {
      // Inactive - start timer on press
      if (PON_check(BTN_NE)) {
        first_press_time = millis();
        start_check = true;
      }
      pwr_dwn_blink = false;
      return false;
    } else {
      // Active - check P_ON state and timers
      if (PON_state()) {
        // Calculate press time
        press_time = millis() - first_press_time;
        if (press_time >= PWR_OFF_TIME) {  // Held for PWR_OFF_TIME - forced PWR_OFF
          if (verb_out) {
            LogOut.println("BTN OFF sec");
          }
          start_check = false;
          pwr_dwn_blink = false;
          return true;
        } else if (press_time >= BTN_PWR_UP_TIME) {  // Held for BTN_PWR_UP_TIME
          if ((RP_PWR_state == PWR_OFF) || (RP_PWR_state == PWR_FAIL)) {
            if (verb_out) {
              LogOut.println("BTN ON sec");
            }
            start_check = false;
            pwr_dwn_blink = false;
            return true;
          } else {
            pwr_dwn_blink = true;
          }
        }
      } else {  // Released before PWR_OFF_TIME
        // Check for P_ON release during PWR_ON
        if (PON_check(BTN_PE) && pwr_dwn_blink && RP_PSCheck() && (RP_PWR_state == PWR_ON)) {
          if (verb_out) {
            LogOut.println("BTN DWN sec");
          }
          start_check = false;
          // pwr_dwn_blink is cleared the next time this function is executed
          return true;
        } else {
          start_check = false;
          pwr_dwn_blink = false;
        }
      }
    }
  }

  return false;
}


/* ### I2C ### */
// Protocol summary (see I2C_protocol_v1r2.md):
//  Write: E3 AD <HW_ID> <CMD>     Read: 4 bytes, reply type depends on the last command, then reverts to status
//  Status: E3 AD <HW_ID> <state>   Ack: E3 33 <HW_ID> <E3_Err>
//  HW ver: E3 C0 <HW_ID> 00        FW ver: E3 C1 <major> <minor>

void set_reply(uint8_t *buf, uint32_t header, uint8_t b2, uint8_t b3) {
  buf[0] = (uint8_t)((header & 0xFF000000) >> 24);
  buf[1] = (uint8_t)((header & 0x00FF0000) >> 16);
  buf[2] = b2;
  buf[3] = b3;
}

void I2C0_request_handler(void) {
  // Interrupt context: send the reply for the most recent command, then fall back to status
  uint8_t reply[I2C_BUFFER_SIZE];
  uint8_t log_ev;

  switch (i2c_pending_response) {
    case I2C_RESP_ERROR:
      set_reply(reply, E3_ERR_ID_HEX, HW_ID, (uint8_t)RP_E3_ERR);
      log_ev = LOG_I2C_TX_ERROR;
      break;

    case I2C_RESP_HW_VERSION:
      set_reply(reply, E3_HWVER_ID_HEX, HW_ID, 0x00);
      log_ev = LOG_I2C_TX_HW_VER;
      break;

    case I2C_RESP_FW_VERSION:
      set_reply(reply, E3_FWVER_ID_HEX, FW_VERSION_MAJOR, FW_VERSION_MINOR);
      log_ev = LOG_I2C_TX_FW_VER;
      break;

    default:  // I2C_RESP_STATUS
      set_reply(reply, E3_ID_HEX, HW_ID, (uint8_t)RP_PWR_state);
      log_ev = LOG_I2C_TX_STATUS;
      break;
  }

  Wire0.write(reply, I2C_BUFFER_SIZE);
  i2c_pending_response = I2C_RESP_STATUS;  // Consumed - revert to default status until the next command
  log_push(log_ev, reply, I2C_BUFFER_SIZE);
}

void I2C0_receive_handler(int numBytes) {
  // Interrupt context: receive a command from the I2C line
  const uint32_t e3_id = E3_ID_HEX + ((uint32_t)HW_ID << 8);
  uint32_t data_id = 0;

  // Safety check for buffer size
  const int MAX_I2C_BYTES = 8;
  if (numBytes > MAX_I2C_BYTES || numBytes < I2C_BUFFER_SIZE) {
    // Drain the buffer and return on invalid size
    while (Wire0.available()) {
      Wire0.read();
    }
    uint8_t n = (uint8_t)numBytes;
    log_push(LOG_I2C_BAD_SIZE, &n, 1);
    return;
  }

  uint8_t data[MAX_I2C_BYTES] = { 0 };  // Initialize to zero

  for (int i = 0; i < numBytes; i++) {
    data[i] = Wire0.read();  // Receive a byte as uint8_t
  }

  log_push(LOG_I2C_RX, data, I2C_BUFFER_SIZE);

  // Check if the data is intended for this board
  data_id = ((uint32_t)data[0] << 24) + ((uint32_t)data[1] << 16) + ((uint32_t)data[2] << 8);

  if (e3_id == data_id) {
    I2C_check_state(data[3]);
  }
}

bool RP_is_off() {
  // Red Pitaya is powered off in these states, so a state change over I2C is not accepted
  return (RP_PWR_state == PWR_OFF) || (RP_PWR_state == PWR_RST) || (RP_PWR_state == PWR_FAIL);
}

void I2C_check_state(uint8_t cmd) {
  // Interrupt context: decode the command and prepare the reply
  uint8_t log_entry[3] = { cmd, E3_OK, 0 };

  switch (cmd) {

    case PWR_UP:
    case PWR_ON:
    case PWR_DWN:
    case PWR_DWN_RST:
      if (RP_is_off()) {
        RP_E3_ERR = E3_NOK;  // Not accepted while Red Pitaya is off
        i2c_state_change = false;
      } else {
        RP_E3_I2C_state = (RP_State)cmd;
        RP_E3_ERR = E3_OK;
        i2c_state_change = true;
      }
      i2c_pending_response = I2C_RESP_ERROR;
      break;

    // HW_VERSION_REQ_CMD (0xFC), VERSION_REQ_CMD (0xFD), TOGGLE_WATCHDOG (0xFE) and VERBOSE_TOGGLE_CMD (0xFF)
    // use values above the valid power state range (PWR_FAIL = 6), so they are safely handled here
    // before the default branch's invalid-state check (state > PWR_FAIL).
    case HW_VERSION_REQ_CMD:
      // Request hardware version - response sent in next I2C request
      i2c_pending_response = I2C_RESP_HW_VERSION;
      i2c_state_change = false;
      break;

    case VERSION_REQ_CMD:
      // Request firmware version - response sent in next I2C request
      i2c_pending_response = I2C_RESP_FW_VERSION;
      i2c_state_change = false;
      break;

    case TOGGLE_WATCHDOG:
      // Toggle watchdog disable flag
      wdt_disable = !wdt_disable;
      RP_E3_ERR = E3_OK;
      i2c_state_change = false;
      i2c_pending_response = I2C_RESP_ERROR;
      log_entry[2] = wdt_disable ? 1 : 0;
      break;

    case VERBOSE_TOGGLE_CMD:
      // Toggle verbose output (the log message is only queued when verbose output is enabled)
      verb_out = !verb_out;
      RP_E3_ERR = E3_OK;
      i2c_state_change = false;
      i2c_pending_response = I2C_RESP_ERROR;
      break;

    default:
      i2c_state_change = false;

      if (cmd > (uint8_t)PWR_FAIL) {
        RP_E3_ERR = E3_ERR;  // Invalid state
      } else {
        RP_E3_ERR = E3_NOK;  // Cannot change to the requested state (PWR_OFF, PWR_RST, PWR_FAIL)
      }
      i2c_pending_response = I2C_RESP_ERROR;
      break;
  }

  log_entry[1] = (uint8_t)RP_E3_ERR;
  log_push(LOG_I2C_CMD, log_entry, 3);
}


/* Setup */
// the setup function runs once when you press reset or power the board
void setup() {
  // Drive the Red Pitaya control outputs first, before anything else, so Red Pitaya is not
  // switched on by mistake: pinMode(OUTPUT) starts the pin LOW, which would mean "RP on" for PWR_ON_PIN.
  pinMode(PWR_ON_PIN, OUTPUT);      // Power ON signal for Red Pitaya (inverted)
  digitalWrite(PWR_ON_PIN, HIGH);   // Red Pitaya off
  pinMode(E3_SHDN_PIN, OUTPUT);     // Shutdown signal for Red Pitaya
  digitalWrite(E3_SHDN_PIN, LOW);   // No shutdown request

  // LEDs (active low) - switch off straight away
  pinMode(LED_GREEN_PIN, OUTPUT);
  LED_off(LED_GREEN_PIN);
  pinMode(LED_RED_PIN, OUTPUT);
  LED_off(LED_RED_PIN);

  // Inputs
  pinMode(PWR_ON_CN_PIN, INPUT);    // Connector Power ON signal
  pinMode(PWR_ON_PB_PIN, INPUT);    // Button Power ON signal
  pinMode(E3_WDT_KICK_PIN, INPUT);  // Watchdog timer kick from Red Pitaya
  pinMode(PS_POR_PIN, INPUT);       // Monitor Power Supply Ready activity from Red Pitaya (Power ON Reset)

  // State machine starting point (set before I2C starts, as the I2C handlers read it)
  RP_PWR_state = PWR_OFF;  // Start in OFF state
  RP_E3_ERR = E3_OK;
  RP_E3_I2C_state = PWR_UP;

  // Initialize button functions
  PON_init();

  // I2C and UART init
#if VERBOSE_USB_ENABLE
  Serial.begin(VERBOSE_BAUD);             // Start USB CDC serial (verbose output)
#endif
#if VERBOSE_UART_ENABLE
  SerialUART1.begin(VERBOSE_BAUD);        // Start UART interface
#endif
  Wire0.begin(I2C_ADDR);                  // Start I2C0 - available at address I2C_ADDR
  Wire0.setClock(400000);                 // Set I2C speed
  Wire0.onReceive(I2C0_receive_handler);  // On I2C receive and request from master execute a handler function
  Wire0.onRequest(I2C0_request_handler);
  /*
    // I2C1 not implemented currently
    Wire1.begin(I2C_ADDR);                  // Start I2C1
    Wire1.setClock(400000);
    Wire1.onReceive(I2C1_receive_handler);
    Wire1.onRequest(I2C1_request_handler);
  */
}

// the loop function runs over and over again forever
void loop() {

  PON_update();  // Debounce P-ON inputs
  log_flush();   // Print messages queued by the I2C handlers

  switch (RP_PWR_state) {

    case PWR_UP:
      if (first) {
        RP_powerup();                               // Turn on Red Pitaya power
        LED_blink(0, 0, true);                      // Reset LED states
        RP_WDTKickCheck(false, wdt_disable, true);  // Reset WDT state
        first = false;                              // disable first time state
        pwr_on_timer = millis();                    // Timer to switch state to PWR_ON if WDT is working
        wdt_start = false;                          // Start checking WDT
        pwr_check_start = false;                    // Start checking Power

        if (verb_out) {
          LogOut.println("PWR_UP");
        }
      }

      /* I2C forced state change */
      if (i2c_state_change) {
        i2c_state_change = false;
        RP_PWR_state = RP_E3_I2C_state;  // Change state to the requested one (no check if already in that state)
        first = true;
        break;
      }

      /* LED Blink */
      LED_blink(LED_GREEN_PIN, BLINK_TIME, false);  // Blink Green LED with 1 Hz

      /* Check Power Supply start condition */
      if ((millis() - pwr_on_timer >= PWR_CHECK_TIME) && !pwr_check_start) {
        pwr_check_start = true;

        if (verb_out) {
          LogOut.println("Power check start");
        }
      }

      /* Check Power Supply */
      if (pwr_check_start && !RP_PSCheck()) {
        RP_reboot_cnt(false, false);  // Increase reboot counter
        RP_PWR_state = PWR_RST;
        first = true;

        if (verb_out) {
          LogOut.println("Power failure PWR UP");
        }
        break;
      }

      /* Watchdog disabled over I2C: continue to PWR_ON once the boot time has passed and power is good */
      if (wdt_disable && RP_PSCheck() && (millis() - pwr_on_timer >= BOOT_TIME)) {
        RP_PWR_state = PWR_ON;
        first = true;
        break;
      }

      /* Check WDT start condition */
      if ((millis() - pwr_on_timer >= RP_WDT_BOOT_TIME) && !wdt_start && !wdt_disable) {
        wdt_start = true;                           // Prevent recheck after first execution
        RP_WDTKickCheck(false, wdt_disable, true);  // Reset WDT timer

        if (verb_out) {
          LogOut.println("WDT start");
        }
      }

      /* Check WDT */
      if (wdt_start && RP_PSCheck()) {
        if (RP_WDTKickCheck(true, wdt_disable, false) == 0) {
          if (millis() - pwr_on_timer >= BOOT_TIME) {  // If WDT works
            RP_PWR_state = PWR_ON;
            first = true;
          }
        } else {
          // Reset Red Pitaya and clear flags
          RP_reboot_cnt(false, false);  // Increase reboot counter
          RP_PWR_state = PWR_RST;
          first = true;

          if (verb_out) {
            LogOut.println("WDT fail PWR UP");
          }
          break;
        }
      }

      if (RP_power_on_off(false)) {
        RP_PWR_state = PWR_OFF;
        first = true;
      }

      // End PWR_UP state code
      break;

    case PWR_ON:

      if (first) {
        RP_powerup();                               // Turn on Red Pitaya power
        LED_blink(0, 0, true);                      // Reset LED states
        RP_WDTKickCheck(false, wdt_disable, true);  // Reset WDT
        first = false;                              // disable first time state
        wdt_start = true;                           // Start checking WDT
        pwr_on_stable = false;                      // Reboot counter is cleared after PWR_ON_STABLE_TIME
        pwr_on_stable_timer = millis();

        LED_on(LED_GREEN_PIN);  // Turn on Green LED

        if (verb_out) {
          LogOut.println("PWR_ON");
        }
      }

      /* I2C forced state change */
      if (i2c_state_change) {
        i2c_state_change = false;
        RP_PWR_state = RP_E3_I2C_state;  // Change state to the requested one (no check if already in that state)
        first = true;
        break;
      }

      /* Red Pitaya has been running long enough - only consecutive failures count towards PWR_FAIL */
      if (!pwr_on_stable && (millis() - pwr_on_stable_timer >= PWR_ON_STABLE_TIME)) {
        pwr_on_stable = true;
        RP_reboot_cnt(true, false);

        if (verb_out) {
          LogOut.println("PWR_ON stable");
        }
      }

      /* Fast LED blink */
      if (pwr_dwn_blink) {
        LED_blink(LED_GREEN_PIN, BLINK_TIME / LED_FAST_BLINK_DIVISOR, false);  // 4 Hz Green blink - ready to power down
      }

      /* WDT and power check */
      if ((RP_WDTKickCheck(true, wdt_disable, false) == 1) || !RP_PSCheck()) {
        RP_reboot_cnt(false, false);  // Increase reboot counter
        RP_PWR_state = PWR_RST;
        first = true;

        if (verb_out) {
          if (!RP_PSCheck()) {
            LogOut.println("Power failure PWR ON");
          } else {
            LogOut.println("WDT fail PWR ON");
          }
        }
        break;
      }

      /* Power off procedure */
      if (RP_power_on_off(false)) {
        first = true;
        if (pwr_dwn_blink && RP_PSCheck()) {
          RP_PWR_state = PWR_DWN;
        } else {
          RP_PWR_state = PWR_OFF;
        }
      }

      // End PWR_ON state code
      break;

    case PWR_DWN_RST:  // Reboot after entering power down

      if (first) {
        RP_shutdown();               // Send shutdown signal to RP
        LED_blink(0, 0, true);       // Reset LED states
        RP_reboot_cnt(true, false);  // Reset boot time counter
        first = false;               // disable first time state
        shut_down_timer = millis();  // Start PWR RST timer

        if (verb_out) {
          LogOut.println("PWR_DWN_RST");
        }
      }

      /* I2C forced state change */
      if (i2c_state_change) {
        i2c_state_change = false;
        RP_PWR_state = RP_E3_I2C_state;  // Change state to the requested one (no check if already in that state)
        first = true;
        break;
      }

      /* Red LED blink */
      LED_blink(LED_RED_PIN, BLINK_TIME * LED_SLOW_BLINK_MULTIPLIER, false);  // 0.5 Hz

      /* Check for state switch conditions */
      /* !RP_PSCheck() allows early exit once shutdown is confirmed (PS_POR low is expected here) */
      if (!RP_PSCheck() || RP_power_on_off(false) || (millis() - shut_down_timer >= PWR_DOWN_TIME)) {
        RP_PWR_state = PWR_RST;  // Switch to reset state
        first = true;
        if (!RP_PSCheck() && verb_out) {
          LogOut.println("Shutdown confirmed PWR_DWN_RST");
        }
      }

      // End PWR_DWN_RST state code
      break;

    case PWR_OFF:

      if (first) {
        RP_poweroff();               // Turn off Red Pitaya power
        LED_blink(0, 0, true);       // Reset LED states and times
        LED_pwrOff_flash(true);      // Reset PWR OFF LED state and times
        RP_reboot_cnt(true, false);  // Reset boot time counter
        RP_power_on_off(true);       // Reset power_on_off flag
        wdt_disable = false;         // Re-enable watchdog on full power cycle
        i2c_state_change = false;    // Discard any stale I2C state change request
        first = false;

        if (verb_out) {
          LogOut.println("PWR_OFF");
        }
      }

      /* LED blink once every 10 s*/
      LED_pwrOff_flash(false);

      /* Power on procedure */
      if (RP_power_on_off(false)) {
        RP_PWR_state = PWR_UP;
        first = true;
      }

      // End PWR_OFF state code
      break;

    case PWR_RST:

      // Start reset procedure
      if (first) {
        RP_poweroff();             // Turn off Red Pitaya power
        LED_blink(0, 0, true);     // Reset LED states and times
        RP_power_on_off(true);     // Reset button state
        i2c_state_change = false;  // Discard any I2C command queued before the reset
        pwr_on_timer = millis();   // Boot timer
        first = false;

        if (verb_out) {
          LogOut.println("PWR_RST");
        }
      }

      /* Reboot after PWR_RST_TIME seconds, or fail after MAX_REBOOT_COUNT consecutive failures */
      if (millis() - pwr_on_timer >= PWR_RST_TIME) {
        if (RP_reboot_cnt(false, true) < MAX_REBOOT_COUNT) {
          RP_PWR_state = PWR_UP;
        } else {
          RP_PWR_state = PWR_FAIL;
        }
        first = true;
      }

      /* Power off procedure */
      if (RP_power_on_off(false)) {
        RP_PWR_state = PWR_OFF;
        first = true;
      }

      // End PWR_RST state code
      break;

    case PWR_FAIL:

      if (first) {
        RP_poweroff();               // Turn off Red Pitaya power
        LED_blink(0, 0, true);       // Reset LED states and times
        RP_reboot_cnt(true, false);  // Reset boot time counter
        RP_power_on_off(true);       // Reset power_on_off flag
        i2c_state_change = false;    // Discard any stale I2C state change request
        first = false;

        if (verb_out) {
          LogOut.println("PWR_FAIL");
        }
      }

      /* Red LED on */
      LED_on(LED_RED_PIN);

      /* Leave PWR_FAIL with the P-ON button */
      if (RP_power_on_off(false)) {
        RP_PWR_state = PWR_OFF;
        first = true;
      }

      // End PWR_FAIL state code
      break;

    default:
      // PWR_DWN (so that the board shuts down properly in case of program errors)

      if (first) {
        RP_shutdown();               // Send shutdown signal to RP
        LED_blink(0, 0, true);       // Reset LED states
        first = false;               // disable first time state
        shut_down_timer = millis();  // Start PWR OFF timer

        if (verb_out) {
          LogOut.println("PWR_DWN");
        }
      }

      /* I2C forced state change */
      if (i2c_state_change) {
        i2c_state_change = false;
        RP_PWR_state = RP_E3_I2C_state;  // Change state to the requested one (no check if already in that state)
        first = true;
        break;
      }

      /* Red LED blink */
      LED_blink(LED_RED_PIN, BLINK_TIME * LED_SLOW_BLINK_MULTIPLIER, false);  // 0.5 Hz

      /* Check for one of PWR_OFF condition */
      if (!RP_PSCheck() || RP_power_on_off(false) || (millis() - shut_down_timer >= PWR_DOWN_TIME)) {
        // Power down Red Pitaya and clear flags
        RP_PWR_state = PWR_OFF;
        first = true;

        if (!RP_PSCheck() && verb_out) {
          LogOut.println("Shutdown confirmed PWR_DWN");
        }
      }

      // End PWR_DWN state code
      break;
  }
}
