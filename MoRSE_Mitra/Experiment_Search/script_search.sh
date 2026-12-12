#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main_search
rm -rf Sigma_map1 Server_map2

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main_search main_search.cpp \
    ../../Mitra/Utilities.cpp \
    ../../Mitra/Setup.cpp \
    ../../Mitra/Update.cpp \
    ../../Mitra/Search.cpp \
    ../src/BRC.cpp \
    ../src/Setup.cpp \
    ../src/Update.cpp \
    ../src/Search.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
