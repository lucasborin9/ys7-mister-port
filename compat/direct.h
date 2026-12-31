#include "windows.h"
#define _mkdir(p) CreateDirectoryA(p, 0)
