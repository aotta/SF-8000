#pragma once
#define SSD1306_SWITCHCAPVCC 2
#define SSD1306_WHITE 1
struct Adafruit_SSD1306 { Adafruit_SSD1306(int,int,void*,int,long,long){} bool begin(int,int){return false;} void setRotation(int){} void clearDisplay(){} void setTextSize(int){} void setTextColor(int){} void setCursor(int,int){} void print(const char*){} void display(){} };
