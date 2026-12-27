#pragma once
#include <cstdint>
#include <memory>

class SyphonPort
{
public:
    static bool supported();
    static std::unique_ptr<SyphonPort> create (int width, int height, const char* name);
    virtual ~SyphonPort() = default;
    virtual bool hasClients() const = 0;
    virtual bool publish (const uint8_t* bgra) = 0;
};
