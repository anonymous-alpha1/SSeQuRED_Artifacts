#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main main.txt
rm -rf Sigma_map1 Server_map2

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main main.cpp \
    ../../Mitra/Utilities.cpp \
    ../../Mitra/Setup.cpp \
    ../../Mitra/Update.cpp \
    ../../Mitra/Search.cpp \
    ../../Pi/src/Utilities.cpp \
    ../../Pi/src/Search.cpp \
    ../src/Setup.cpp ../src/Update.cpp ../src/Search.cpp ../src/Utilities.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
