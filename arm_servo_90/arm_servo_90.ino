

#include <ESP32Servo.h>
Servo myservo1;          // create servo object to control a servo
Servo myservo2;
Servo myservo3;
Servo myservo4;
Servo myservo5;

void setup() {
  myservo1.attach(25);   // set the control pin of 25
  myservo2.attach(26); 
  myservo3.attach(27); 
  myservo5.attach(33);  
  myservo4.attach(4); 
}

void loop() {
  myservo1.write(90); 
  myservo2.write(90);
  myservo3.write(90);
  myservo4.write(90);
  myservo5.write(90);
}
