/*
    Pins:
        A2, A3      : encoder
        2           : zero cross detector
        A4, A5      : I2C LCD
        12          : button
        4           : triac
        3 (PWM)     : fan
        10          : buzzer
        5           : internal Temp sensor
        6, 7        : external Temp sensor

    Quadrature Encoder reading based on code by Dr. Rainer Hessmer, found on:
    http://www.hessmer.org/blog/2011/01/30/quadrature-encoder-too-fast-for-arduino/
*/

// Function declarations
    void setup();
    void loop();
    void HandleEncoderInterrupt();
    void HandleZeroCrossInterrupt();
    void buttonPinChangeInterrupt();
    void setMenuItem(int item, int p);
    void updateTargetTempDisplay();
    void updateRegulatorModeDisplay();
    void updateOutputPowerDisplay();
    void updateTimerModeDisplay();
    void updateTimerValueDisplay();
    void updateTempValueDisplay(char value);
    void sendSerialData(char* sensor, int data);
    void sendSerialTempData();

// Defines
    // Indicate that port D will not be used for pin change interrupts
    #define NO_PORTD_PINCHANGES

// Includes
    // library for high performance reads and writes by jrraines
       // see http://www.arduino.cc/cgi-bin/yabb2/YaBB.pl?num=1267553811/0
       // and http://code.google.com/p/digitalwritefast/
    #include <digitalWriteFast.h>

    // I2C LCD
    // Get the LCD I2C Library here: 
    // https://bitbucket.org/fmalpartida/new-liquidcrystal/downloads
    #include <Wire.h>
    #include <LiquidCrystal_I2C.h>

    // Handle button interrupt
    // https://code.google.com/p/arduino-pinchangeint/
    #include <PinChangeInt.h>

    // Packets for Dallas OneWire devices
    #include <OneWire.h>
    #include <DallasTemperature.h>

// Constants and variables
    // Power control
    const byte ZERO_CROSS_DETECTOR_PIN = 2;
    const byte ZERO_CROSS_INTERRUPT = 0;
    const byte TRIAC_PIN = 4;
    volatile byte zeroCount;
    volatile byte outputPower;
    volatile byte regulatorState = 0; // State of the output when running auto mode
    volatile byte prevRegulatorState = 1; // Initialized to a value != regulator state.
                                         // This will trigger a serial print indicating
                                         // what the current status is.
                                         // (Useful if you are plotting the output state/power)
    int outputPowerManual;

    const byte TRIAC_MAX_TEMP = 80; // Maximum temp for triac. Force turn off if reached.
    bool triacEmergencyOff; // Set when intTemp > TRIAC_MAX_TEMP, forcing triac off.
                            // Cleared when temp < FAN_MAX_TEMP

    // Fan control
    const byte FAN_PIN = 3; // Fan should be connected to a PWM-pin !!! (3 or 11)
    const byte FAN_START_TEMP = 30; // Lower limit for fan to start.
    const byte FAN_MAX_TEMP = 60; // Limit when fan should be set to max speed.
    const byte FAN_MIN_SPEED = 30; // Lowest speed of the fans. Set when intTemp > FAN_START_TEMP
    byte fanBoost = 10;

    // Buzzer
    const byte BUZZER_PIN = 10;
    unsigned long buzzerPrevMillis;
    const byte BUZZER_INTERVAL = 100;
    const int BUZZER_PAUSE = 800;
    char beepCount = 4; // Set > 0 to start the Buzzer
    char savedBeepCount; 
    char beepReps;

    // Quadrature encoder
    const byte ENCODER_A_PIN = A2;
    const byte ENCODER_B_PIN = A3;
    volatile int encoderTicks;

    // Button
    const byte BUTTON_PIN = 11;
    volatile byte buttonState;

    // Regulator modes
    const byte REGULATOR_MODE_MANUAL = 0;
    const byte REGULATOR_MODE_AUTO_P = 1;
    //const byte REGULATOR_MODE_AUTO_PID = 2;
    char regulatorMode;
    
    // Timer
    const byte TIMER_MODE_PAUSED = 0;
    const byte TIMER_MODE_RUNNING = 1;
    char timerMode;
    unsigned long timerPrevMillis;
    const int TIMER_INTERVAL = 50; // How often the timer value is updated.
    int timerValue; // countdown timer value, in seconds.
    int lastTimerValue;
    volatile int timerTick;

    // Menu items
    const byte MENU_TARGET_TEMP = 0;
    const byte MENU_REGULATOR_MODE = 1;
    const byte MENU_OUTPUT_POWER = 2;
    const byte MENU_TIMER_MODE = 3;
    const byte MENU_TIMER_VALUE = 4;
    char menuItem;

    // LCD
    // Set the pins on the I2C chip used for LCD connections:
    //                    addr, en,rw,rs,d4,d5,d6,d7,bl,blpol
    LiquidCrystal_I2C lcd(0x27, 2, 1, 0, 4, 5, 6, 7, 3, POSITIVE);

    // Temperature and sensors
    OneWire oneWire0(5);
    OneWire oneWire1(6);
    OneWire oneWire2(7);
    DallasTemperature intTempSensor0(&oneWire0);
    DallasTemperature extTempSensor0(&oneWire1);
    DallasTemperature extTempSensor1(&oneWire2);
    double extTempSensor0Value = -127;
    double extTempSensor1Value = -127;
    int intTempSensor0Value = -127;
    double targetTemp = 0;
    unsigned long tempReportPrevMillis;
    const int TEMP_REPORT_INTERVAL = 1000; // How often temp data is sent over serial.

void setup() {
    Serial.begin(115200);
  
    // Set output pins
    pinMode(TRIAC_PIN, OUTPUT);
    digitalWrite(TRIAC_PIN, LOW);
    pinMode(FAN_PIN, OUTPUT);
    digitalWrite(FAN_PIN, LOW);
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);

    // LCD
    lcd.begin(20, 4);
    lcd.clear();
    lcd.setBacklight(1);
    lcd.setCursor(0,0);
    lcd.print(F("BeerTempControl v2.4"));

    // Button
    pinMode(BUTTON_PIN, INPUT);
    digitalWrite(BUTTON_PIN, HIGH); // turn on pullup resistor
    // Attach pin change interrupt to button.
    PCintPort::attachInterrupt(BUTTON_PIN, &buttonPinChangeInterrupt, FALLING);
    
    // Encoder
    pinMode(ENCODER_A_PIN, INPUT);
    pinMode(ENCODER_B_PIN, INPUT);
    digitalWriteFast(ENCODER_A_PIN, HIGH); // Turn on pullup resistors
    digitalWriteFast(ENCODER_B_PIN, HIGH);
    // Attach pin change interrupt to one of the encoder pins.
    PCintPort::attachInterrupt(ENCODER_A_PIN, &HandleEncoderInterrupt, RISING);

    // Power control
    pinMode(ZERO_CROSS_DETECTOR_PIN, INPUT);
    attachInterrupt(ZERO_CROSS_INTERRUPT, HandleZeroCrossInterrupt, RISING);
    regulatorMode = REGULATOR_MODE_MANUAL;
    
    // Temperature sensors
    extTempSensor0.begin();
    extTempSensor0.setWaitForConversion(false);
    extTempSensor0.setResolution(12);

    extTempSensor1.begin();
    extTempSensor1.setWaitForConversion(false);
    extTempSensor1.setResolution(12);

    intTempSensor0.begin();
    intTempSensor0.setWaitForConversion(false);
    intTempSensor0.setResolution(9);

    delay(1000);
    lcd.clear();
    updateTargetTempDisplay();
    updateRegulatorModeDisplay();
    updateOutputPowerDisplay();
    updateTimerModeDisplay();
    updateTimerValueDisplay();
    updateTempValueDisplay(0);
    updateTempValueDisplay(1);
    updateTempValueDisplay(2);
    setMenuItem(menuItem, 1);

    // Print static info on display
    // °C for target temp
    lcd.setCursor(6, 0);
    lcd.print((char)223);
    lcd.print(F("C"));
    // °C for sensor temps
    for(int i = 0; i< 3; i++) {
        lcd.setCursor(18, i);
        lcd.print((char)223);
        lcd.print(F("C"));
    }
    // T1 & T2 for external sensors
    lcd.setCursor(9, 0);
    lcd.print(F("T1:"));
    lcd.setCursor(9, 1);
    lcd.print(F("T2:"));
    // % for output power
    lcd.setCursor(4, 2);
    lcd.print(F("%"));
    // "Timer:"
    lcd.setCursor(0, 3);
    lcd.print(F("Timer:"));

    // Set PWM frequency to ~30Hz instead of ~1kHz to stop fans from sounding awful.
    TCCR2B = TCCR2B & 0b11111000 | 0x07;
}

void loop() {

    // Check current time.
    unsigned long currentMillis = millis();

    // Request temperature from sensors
    extTempSensor0.requestTemperatures();
    extTempSensor1.requestTemperatures();
    intTempSensor0.requestTemperatures();
    
    // Save sensor temp and update display
    if (extTempSensor0.isConversionAvailable(0) == 1) {
        extTempSensor0Value = extTempSensor0.getTempCByIndex(0);
        updateTempValueDisplay(0);
    }
    if (extTempSensor1.isConversionAvailable(0) == 1) {
        extTempSensor1Value = extTempSensor1.getTempCByIndex(0);
        updateTempValueDisplay(1);
    }
    if (intTempSensor0.isConversionAvailable(0) == 1) {
        intTempSensor0Value = intTempSensor0.getTempCByIndex(0);
        updateTempValueDisplay(2);
    }

    // If we are in auto-P mode, use On/Off-regulator
    if (regulatorMode == REGULATOR_MODE_AUTO_P) {
        // Check what the output state should be
        // Set the output power
        if ((extTempSensor0Value < targetTemp) && (extTempSensor0Value > -100)) {
            regulatorState = 1;
            outputPower = outputPowerManual;
        } else {
            regulatorState = 0;
            outputPower = 0;
        }
    } else if (regulatorMode == REGULATOR_MODE_MANUAL) {
        outputPower = outputPowerManual;
        regulatorState = 1;
    }

    // If regulatorState changed
    //     force a change in triac state and send data over serial
    if (regulatorState != prevRegulatorState) {
        zeroCount = 98; // Force triac to toggle "instantly" (within 40ms)
        sendSerialData(":O:", outputPower);
    }
    prevRegulatorState = regulatorState;

    updateOutputPowerDisplay();

    // Abnormal operation modes:
    // -------------------------------------------------------------------------
    // If internal temp is less than -100, sensor has reported wrong and is broken.
    // Set fans to full speed just in case.
    if (intTempSensor0Value < -100) {
        analogWrite(FAN_PIN, 255);

    // If triac reaches TRIAC_MAX_TEMP, force turn off triac and set fan speed to max.
    } else if (intTempSensor0Value >= TRIAC_MAX_TEMP) {
        analogWrite(FAN_PIN, 255);
        triacEmergencyOff = 1;
        beepReps = 0;
        beepCount = 2; // Set number of beeps from buzzer.
                       // Since we will enter here every round in the loop,
                       // beepCount gets set to 2 every time and the buzzer continues
                       // to beep as long as the triac is too hot.

    // Normal operation modes:
    // -------------------------------------------------------------------------
    // If internal temp is more than FAN_MAX_TEMP, set fans to full speed.
    } else if (intTempSensor0Value >= FAN_MAX_TEMP) {
        analogWrite(FAN_PIN, 255);

    // Above fanCutoff, set fanspeed based on internal temp.
    } else if (intTempSensor0Value >= FAN_START_TEMP) {
        // If we have been in emergency off mode, enable triac here again.
        triacEmergencyOff = 0;

        // Check if we should boost fan.
        // Boost is used when fan has been off to make sure it starts ok.
        if (fanBoost > 0) {
            analogWrite(FAN_PIN, 255);
            fanBoost--;
        } else {
            analogWrite(FAN_PIN, map(intTempSensor0Value, FAN_START_TEMP, FAN_MAX_TEMP, FAN_MIN_SPEED, 255));
            fanBoost = 0;
        }

    // Fans are not needed until above fanCutoff.
    } else {
        analogWrite(FAN_PIN, 0);
        fanBoost = 10; // Number of main-loop-cycles the fan should be boosted on startup.
    }

    // Check if time to send temp data
    if ((unsigned long)(currentMillis - tempReportPrevMillis) >= TEMP_REPORT_INTERVAL) {
        sendSerialTempData();
        tempReportPrevMillis = currentMillis;
    }

    // Update timer display.
    if (timerTick >= TIMER_INTERVAL) {
        timerTick = timerTick - TIMER_INTERVAL;
        if (timerMode == TIMER_MODE_RUNNING) {
            // decrease the timer value.
            timerValue--;
            // If we are at 0 seconds left.
            if (timerValue <= 0) {
                timerValue = 0;
                timerMode = TIMER_MODE_PAUSED; // Stop Timer.
                beepCount = 8; // Set number of beeps from buzzer.
                beepReps = 3; // Set number of times "beepCount" should be repeated.
                updateTimerModeDisplay(); // Change the menu item for starting/pausing the timer
            }
            updateTimerValueDisplay(); // Update the timer on the display
        }
    }

    // Beep
    if ((beepCount > 0) && ((unsigned long)(currentMillis - buzzerPrevMillis) >= BUZZER_INTERVAL)) {
        // Save the number of beeps per rep.
        if (savedBeepCount == 0) {
            savedBeepCount = beepCount;
        }
        beepCount--;
        if (beepCount <= 0){
            beepCount = 0;
            digitalWriteFast(BUZZER_PIN, LOW);
            lcd.setBacklight(1);            
        } else {
            byte newState = !digitalReadFast(BUZZER_PIN);
            digitalWriteFast(BUZZER_PIN, newState);
            lcd.setBacklight(newState);
        }
        buzzerPrevMillis = currentMillis;
    }
    // Beep repeat
    // If beepCount == 0 and we have beepReps left to perform, reset beepCount.
    if ((beepCount == 0) && (beepReps >= 0) && ((unsigned long)(currentMillis - buzzerPrevMillis) >= BUZZER_PAUSE)) {
        beepReps--;
        if (beepReps < 0) {
            savedBeepCount = 0;
            timerValue = lastTimerValue;
            updateTimerValueDisplay();
        } else {
            beepCount = savedBeepCount;
        }
    }

    // If encoder value is updated, perform a menu action
    if (encoderTicks != 0) {
        // If button is NOT pressed when encoder was turned, change menu item.
        static int menuScaling = 0;
        if (digitalReadFast(BUTTON_PIN)) {
            menuScaling += encoderTicks;
            if (menuScaling >= 4) {
                setMenuItem(menuItem, 0);
                menuScaling = 0;
                menuItem--;
            } else if (menuScaling <= -4) {
                setMenuItem(menuItem, 0);
                menuScaling = 0;
                menuItem++;
            }
            if (menuItem < 0) {menuItem = 4;}
            else if (menuItem > 4) {menuItem = 0;}
            setMenuItem(menuItem, 1);
        // If the button was pressed, we change the value of the current menu item.
        } else {
            menuScaling = 0; // If we make a change in a menu item, reset menuScaling
                             // so that the cursor does not jump when button is released
                             // and encoder is turned a small bit.

            // Velocity scaling
            int encoderStep = 1;
            if (encoderTicks >= 10) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? 600 : 50;
            } else if (encoderTicks >= 6) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? 60 : 20;
            } else if (encoderTicks >= 3) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? 30 : 10;
            } else if (encoderTicks <= -10) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? -600 : -50;
            } else if (encoderTicks <= -6) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? -60 : -20;
            } else if (encoderTicks <= -3) {
                encoderStep = (menuItem == MENU_TIMER_VALUE) ? -30 : -10;
            } else if (encoderTicks < 0) {
                encoderStep = -1;
            }

            switch (menuItem) {
                // Change the target temp
                case MENU_TARGET_TEMP:{
                    targetTemp += 0.5 * encoderStep;
                    if (targetTemp < 0) {targetTemp = 0;}
                    if (targetTemp > 255) {targetTemp = 255;}
                    updateTargetTempDisplay();


    // Debug - set the "measured" internal temp to the target temp
    //intTempSensor0Value = (int)targetTemp;



                } break;
                
                // Switch between auto and manual mode. Handled in button interrupt.
                case MENU_REGULATOR_MODE:{} break;
                
                // Change the output power
                case MENU_OUTPUT_POWER:{
                        outputPowerManual += encoderStep;
                        if (outputPowerManual < 0) {
                            outputPowerManual = 0;
                            // If we turn down to 0, turn off TRIAC NOW.
                            // It might be up to 2 seconds until it is turned off.
                            digitalWriteFast(TRIAC_PIN, LOW);
                        } else if (outputPowerManual > 100) {
                            outputPowerManual = 100;
                        }

                        // Update the output power of we are running manual mode
                        if (regulatorMode == REGULATOR_MODE_MANUAL) {
                            outputPower = outputPowerManual;
                        }
                    updateOutputPowerDisplay();
                } break;
                
                // Start/Stop timer. Handled in button interrupt.
                case MENU_TIMER_MODE:{} break;
                
                // Change countdown timer value.
                case MENU_TIMER_VALUE:{
                    timerValue += encoderStep;
                    if (timerValue < 0) {timerValue = 0;}
                    // suitable value for int, 9*3600 = 32400, int limit = 32767
                    if (timerValue > 3600*9) {timerValue = 3600*9;}
                    lastTimerValue = timerValue;
                    updateTimerValueDisplay();

/*
                    timerValue2 += encoderStep;
                    if (timerValue2 < 0) {timerValue2 += 86400;}
                    if (timerValue2 >= 86400) {timerValue2 = 0;}
                    updateTimerValue2Display();
*/
                } break;
            }
        }

        encoderTicks = 0;
    }
    
    // Check if button has been pressed
    if (buttonState > 0) {
        buttonState = 0;

        if (menuItem == MENU_REGULATOR_MODE) {
            regulatorMode = 1 - regulatorMode; // Toggle regulatorMode between manual and autoP
                                               // Needs to be updated when we have autoPID as well
            updateRegulatorModeDisplay(); // Show new mode on display
/*            if (regulatorMode == REGULATOR_MODE_MANUAL) {
                outputPower = outputPowerManual;
            }*/
            updateOutputPowerDisplay();
        } else if (menuItem == MENU_TIMER_MODE) {
            timerMode = 1 - timerMode;
            if (timerValue == 0) {timerMode = TIMER_MODE_PAUSED;} // If timerValue is 0, stop timer
            // If timer is running, reset buzzer.
            // This silences the buzzer if timer is started again.
            if (timerMode == TIMER_MODE_RUNNING) {
                beepCount = -1;
                beepReps = 0;
            }
            updateTimerModeDisplay();
        }
    }

} // End loop()

// Interrupt service routines for the quadrature encoder
void HandleEncoderInterrupt()
{
    // Since the interrupt will only fire on 'rising' we don't need to read pin A, we know it is high.
    // Reduces the resolution of the encoder by a factor 4, but ISR becomes shorter.
    bool encoderBSet = digitalReadFast(ENCODER_B_PIN);
    encoderTicks -= encoderBSet ? +1 : -1;
}

// Interrupt service routines for the zero cross detector
void HandleZeroCrossInterrupt() {
    timerTick++;
    if (triacEmergencyOff) {
        digitalWriteFast(TRIAC_PIN, LOW);
        return;
    }

    // Increase zero count
    zeroCount++;
    // If we are @ 100, reset counter
    if (zeroCount >= 100) {
        zeroCount = 0;
        // Turn off the TRIAC at the start of every 100th full wave, 
        //   unless outputPower == 100, then we do not turn off the TRIAC.
        if (outputPower < 100) {
            digitalWriteFast(TRIAC_PIN, LOW);
        }
    // If we have "outputPower" pulses left until 100, turn on TRIAC
    } else if (zeroCount + outputPower >= 100) {
        digitalWriteFast(TRIAC_PIN, HIGH);
    }
}

void buttonPinChangeInterrupt() {
    buttonState++;
}

// Draws the char that indicates the selected item to edit.
void setMenuItem(int item, int p) {
/*
    /--------------------\
0   |>120.0°C T1:000.00°C|
1   |>Manual  T2:000.00°C|
2   |>100% ##########35°C|
3   |Timer:>Start>0:00:00|
    \--------------------/
     0123456789  12 15 18
               10 13 16 19
                11 14 17
*/

    switch (item) {
        case MENU_TARGET_TEMP:
            lcd.setCursor(0, 0);
            break;
        case MENU_REGULATOR_MODE:
            lcd.setCursor(0, 1);
            break;
        case MENU_OUTPUT_POWER:
            lcd.setCursor(0, 2);
            break;
        case MENU_TIMER_MODE:
            lcd.setCursor(6, 3);
            break;
        case MENU_TIMER_VALUE:
            lcd.setCursor(12, 3);
            break;
    }
    if (p) {
        lcd.print(F(">"));
    } else {
        lcd.print(F(" "));
    }
}
// Updates the LCD with the current target temp
void updateTargetTempDisplay() {
    lcd.setCursor(1, 0);
    if (targetTemp < 100) {lcd.print(F(" "));}
    if (targetTemp < 10) {lcd.print(F(" "));}
    lcd.print(targetTemp, 1);
}

// Updates the LCD with the current regulator mode
void updateRegulatorModeDisplay() {
    lcd.setCursor(1, 1);
    if (regulatorMode == REGULATOR_MODE_MANUAL) {
        lcd.print(F("Manual"));
    } else if (regulatorMode == REGULATOR_MODE_AUTO_P) {
        lcd.print(F("On/Off"));
    } else {
        lcd.print(F("?     "));
    }
}
// Updates the LCD with the current timer mode
void updateOutputPowerDisplay() {
    lcd.setCursor(1, 2);
    if (outputPowerManual < 100) {lcd.print(F(" "));}
    if (outputPowerManual < 10) {lcd.print(F(" "));}
    lcd.print(outputPowerManual);
}


void updateTimerModeDisplay() {
    lcd.setCursor(7, 3);
    if (timerMode == TIMER_MODE_PAUSED) {
        lcd.print(F("Start"));
    } else {
        lcd.print(F("Pause"));
    }
}

// Updates the LCD with the current timer value
void updateTimerValueDisplay() {
    int temp = timerValue;
    byte h = temp / 3600;
    temp -= h * 3600;
    byte m = temp / 60;
    byte s = temp % 60;

    lcd.setCursor(13, 3);
    lcd.print(h);
    lcd.print(F(":"));
    if (m < 10) {lcd.print(F("0"));}
    lcd.print(m);
    lcd.print(F(":"));
    if (s < 10) {lcd.print(F("0"));}
    lcd.print(s);
}
/*
void updateTimerValue2Display() {
    long temp = timerValue2;
    long h = temp / 3600;
    temp -= h * 3600;
    long m = temp / 60;
    long s = temp % 60;

    lcd.setCursor(12, 2);
    if (h < 10) {lcd.print(F("0"));}
    lcd.print(h);
    lcd.print(F(":"));
    if (m < 10) {lcd.print(F("0"));}
    lcd.print(m);
    lcd.print(F(":"));
    if (s < 10) {lcd.print(F("0"));}
    lcd.print(s);
}
*/
// Update the LCD with the measured temperature value
void updateTempValueDisplay(char value) {
    switch (value) {
        case 0:
            lcd.setCursor(12, 0);
            if (extTempSensor0Value < -100) {
                lcd.print(F("   N/A"));
                break;
            }
            if (extTempSensor0Value < 100) {lcd.print(F(" "));}
            if (extTempSensor0Value < 10) {lcd.print(F(" "));}
            lcd.print(extTempSensor0Value, 2);
            break;
        case 1:
            lcd.setCursor(12, 1);
            if (extTempSensor1Value < -100) {
                lcd.print(F("   N/A"));
                break;
            }
            if (extTempSensor1Value < 100) {lcd.print(F(" "));}
            if (extTempSensor1Value < 10) {lcd.print(F(" "));}
            lcd.print(extTempSensor1Value, 2);
            break;
        case 2:
            lcd.setCursor(15, 2);
            if (intTempSensor0Value < -100) {
                lcd.print(F("N/A"));
                break;
            }
            if (intTempSensor0Value >= 0) {lcd.print(F(" "));}
            if (intTempSensor0Value < 10) {lcd.print(F(" "));}
            lcd.print(intTempSensor0Value);
            break;
    }
}

void sendSerialData(char* sensor, int data) {
    Serial.print(millis());
    Serial.print(sensor);
    Serial.print(data);
    Serial.print("\n");
}

void sendSerialTempData() {
    Serial.print(millis());
    Serial.print(":T:");
    Serial.print(intTempSensor0Value);
    Serial.print(":");
    Serial.print(extTempSensor0Value);
    Serial.print(":");
    Serial.println(extTempSensor1Value);
}

