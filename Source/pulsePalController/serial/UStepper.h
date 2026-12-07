#ifndef __USTEPPER_H__
#define __USTEPPER_H__

#include <SerialLib.h>
#include <string.h>

class UStepper
{
public:
    UStepper();
    ~UStepper();
    void initialize();
    bool isConnected() const;
    void setPosition(float voltage);
    void setRelativePosition(float voltage);

private:
    bool probeDevice();
    ofSerial serial;
    bool connected = false;
};

#endif