#pragma once

#include <string>

void* OpenTestWindow(void* parent, int width, int height);
void ResizeTestWindow(void* window, int width, int height);
void CloseTestWindow(void* window);

std::string GetTestName();
