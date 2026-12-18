// usbdisk.h - Configuration's screen in USB disk mode (see usbdisk.c)
#pragma once
#include <stdbool.h>

bool UsbDiskMode(void);   // this boot is USB disk mode: Configuration shows only this screen
void UsbDiskInit(void);
void UsbDiskUpdate(float dt);
void UsbDiskDraw(void);
