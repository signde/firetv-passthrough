// Host stand-in for bionic's sys/system_properties.h: tests/pcm_float_test.cpp defines the function.
#pragma once
#define PROP_VALUE_MAX 92
int __system_property_get(const char *name, char *value);
