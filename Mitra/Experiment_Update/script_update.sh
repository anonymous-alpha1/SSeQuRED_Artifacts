#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main_update
rm -rf Sigma_map1 Server_map2

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main_update main_update.cpp \
    ../Utilities.cpp \
    ../Setup.cpp \
    ../Update.cpp \
    ../Search.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
