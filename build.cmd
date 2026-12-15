@echo off
g++ -std=c++17 -O2 -Wall -Wextra -static -mwindows main.cpp -o HotspotReminder.exe -lwlanapi -lshell32 -ladvapi32 -lgdi32 -luser32
