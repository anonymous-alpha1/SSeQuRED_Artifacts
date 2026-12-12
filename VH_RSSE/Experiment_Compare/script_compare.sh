#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main_compare
rm -rf Server_map Sigma_map1 Server_map2

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main_compare main_compare.cpp \
    ../../Mitra/Utilities.cpp ../../Mitra/Setup.cpp ../../Mitra/Update.cpp ../../Mitra/Search.cpp \
    ../src/Setup.cpp ../src/BuildIndex.cpp ../src/LocalBinaryTree.cpp ../src/Search.cpp ../src/Utilities.cpp \
    ../../Pi/src/Setup.cpp ../../Pi/src/Search.cpp ../../Pi/src/Utilities.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
