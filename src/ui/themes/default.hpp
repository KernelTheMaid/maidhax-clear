#pragma once
#include "theme.h"
#include <vector>

inline std::vector<Theme*> g_themes;
inline Theme* activeTheme = nullptr;


void initThemes();
