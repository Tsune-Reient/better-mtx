#pragma once
struct IDirect3DDevice9;

// Speed and trick distances in metric or imperial units ([Display] Units; units.cpp).
void InstallUnits();
// Takes [Display] Units over; live (game thread).
void UnitsApply();
// Before a UI picture of w x h (on a 640 x 480 screen) is drawn: the speedometer's "mph" <-> "km/h", painted into its
// picture. Only a piece of the dial's size is looked at: UnitsDialSize first.
bool UnitsDialSize(float w, float h);
void UnitsUiDraw(IDirect3DDevice9* dev);
