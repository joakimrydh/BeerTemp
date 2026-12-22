# BeerTemp

Beer brewing temperature controller and timer

## What is this

This is an old project from 2014 when beer brewing was much more relevant and time was
cheaper than money.

## Features

* Controls an electric heater to get the mash to, and keep at, a set temperature
* Manual and automatic heating controls, both duty cycle and max power
* Measure and display the temp using 2 Dallas DS18B20 sensors
* Timer with alarm
* Possible to log temperatures and power over serial

The power control circuit uses a slow control method to reduce EMI. The zero crossing
count start at 0, with the triac off, and when the number of crossings has reached the
expected power level the triac is turned on. When 100 crossings are counted the triac
turns off again and the cycle repeats. This gives a on/off time of 2 seconds, but the
thermal mass is so big that it is not a problem.

## Hardware

An Arduino mini pro interfaces with:

* A 16x4 LCD that displays temperatures, time and control mode
* A triac with zero crossing detector for controlling the heating element
* PWM controlled fan for cooling the triac (it gets hot when switching 10A @ 230VAC)
* Rotary ancoder and button to control the user interface
* Buzzer to indicate that the timer has reached zero, or that there is a problem


An early prototype that of course was not finished for brew day. The DS18B20 sensors are
spliced onto a pair of USB cables:

![prototype](./docs/prototype.jpg)

PCB to connect all the components properly:

![prototype](./docs/pcb.jpg)

All components mounted and programming cable attached:

![prototype](./docs/connection.jpg)

Project mounted in its box and in use;

![prototype](./docs/final.jpg)
