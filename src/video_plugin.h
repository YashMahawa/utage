#pragma once
#include <stdint.h>
struct UtageVideoApi {
    void* (*open)(const char* path, int maxSide);
    void (*close)(void*);
    const uint8_t* (*frame)(void*, int* w, int* h); // null when the shown frame is still current
    void (*done)(void*);
    void (*pause)(void*, int);
};
