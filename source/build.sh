#!/bin/sh
# needs mingw-w64 (gcc + g++ with C++20). vise-sdk/ holds the VISE SDK headers (VISE 0.6.0 sdk/include).
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-function -Wno-unused-variable -I. -c vise-ouroboros.c -o ouro.o
x86_64-w64-mingw32-g++ -std=c++20 -O2 -Ivise-sdk -c death.cpp -o death.o
x86_64-w64-mingw32-g++ -shared -static -s -o vise-ouroboros.asi ouro.o death.o
