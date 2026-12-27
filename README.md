# ESP32 learning projects

Board: ESP32 DevKit (38 pins). Each project has its own folder.

| Folder | What it does |
| --- | --- |
| `esp32_first_test` | Prints chip info, scans WiFi, blinks the on-board LED |
| `phone_led` | Control the on-board LED from a phone over the board's own WiFi |
| `touch_lamp` | Touch pin 4 to switch the on-board LED on and off |
| `reaction_game` | Touch as fast as you can when the LED lights up |
| `parking_sensor` | LED blinks faster as something gets closer to the ultrasonic sensor |
| `parking_web` | Parking sensor with a web page that changes color and beeps |
| `air_piano` | Play notes by moving your hand in front of the sensor |
| `hand_plane` | Fly a plane with your hand and dodge rocks |
| `morse` | Tap Morse code on pin 4 and read the letters on a web page |
| `radar` | Sensor on a servo draws what is around it, with alarm LEDs, buzzer and IR remote (needs the IRremote library) |
| `car` | Drive the robot car from a phone, computer or IR remote (needs IRremote) |
| `car_plus` | Car that dances, roams, guards, has moods and shows a radar (needs IRremote) |
| `arm_servo_90` | ACEBOTT QD007 arm: holds all five servos at 90 degrees for assembly |
| `arm_car` | Car with the ACEBOTT QD007 arm: drive, move the arm, grab, stack blocks, follow a line or a person, record poses |

## Upload

Open a project's `.ino` file in VS Code and press `Cmd+Shift+B`.
The task uses `arduino-cli` from Arduino IDE. The port is set in `.vscode/esp32.sh`.


<img width="1120" height="538" alt="esp32_pinmap" src="https://github.com/user-attachments/assets/3893d737-71be-4599-8d32-0f3504f2762a" />
