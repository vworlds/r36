// usbdisk.h - Options' screen in USB disk mode (see usbdisk.c)
#pragma once
#include <stdbool.h>

bool UsbDiskMode(void);   // this boot is USB disk mode: Options shows only this screen
void UsbDiskInit(void);
void UsbDiskUpdate(float dt);
void UsbDiskDraw(void);
