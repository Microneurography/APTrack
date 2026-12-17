#include "UStepper.h"

#ifdef _WIN32
#include <windows.h>
#else

#include <unistd.h>
#define Sleep(x) usleep((x)*1000)
#endif

UStepper::UStepper()
{
}

UStepper::~UStepper()
{
    if (connected)
    {
        serial.close();
        connected = false;
    }
}

void UStepper::initialize()
{
    connected = false;
    std::cout << "Searching for UStepper..." << std::endl;

    vector<ofSerialDeviceInfo> devices = serial.getDeviceList();

    for (size_t i = 0; i < devices.size(); i++)
    {
        const int id = devices[i].getDeviceID();
        const string name = devices[i].getDeviceName();

        std::cout << "    looking on " << name << std::endl;
        if (!serial.setup(id, 19200))
        {
            continue;
        }
        if (probeDevice())
        {
            connected = true;
            std::cout << "uStepper connected on port: " << name << std::endl;
            return;
        }
        serial.close();
    }
}

bool UStepper::probeDevice()
{
    unsigned char handshakeMessage[2] = {'V', '\n'};
    for (int attempt = 0; attempt < 30; ++attempt)
    {
        if (attempt % 4 == 0)
        {
            serial.writeBytes(handshakeMessage, 2);
        }
        Sleep(50);
        if (serial.available() > 0)
        {
            uint8_t responseBytes[16] = {0};
            const int nRead = serial.readBytes(responseBytes, sizeof(responseBytes));
            if (nRead > 0 && responseBytes[0] == '1')
            {
                serial.flush();
                std::cout << "Found UStepper!" << std::endl;
                return true;
            }
        }
    }

    serial.flush();
    return false;
}

bool UStepper::isConnected() const
{
    return connected;
}

void UStepper::setPosition(float voltage)
{
    if (!connected)
        return;

    std::string str_message = ("S" + std::to_string(voltage) + "\n");
    uint8_t *message = reinterpret_cast<uint8_t *>(str_message.data());
    serial.writeBytes(message, static_cast<int>(str_message.length()));
    while (serial.available() > 0)
    {
        serial.readByte();
    }
}

void UStepper::setRelativePosition(float voltage)
{
    if (!connected)
        return;

    std::string str_message = ("D" + std::to_string(voltage) + "\n");
    uint8_t *message = reinterpret_cast<uint8_t *>(str_message.data());
    serial.writeBytes(message, static_cast<int>(str_message.length()));
    serial.flush();
}
