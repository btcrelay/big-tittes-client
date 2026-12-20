#pragma once

// the build picks the device through targets/<name>/, which defines this
#if !defined(BIGTITTES_LAYOUT_HPP)
#error "no target selected, build through CMake or the Makefile with BIGTITTES_TARGET set"
#endif
#include BIGTITTES_LAYOUT_HPP
