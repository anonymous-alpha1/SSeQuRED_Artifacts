#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main main.txt
rm -rf Server_map

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main main.cpp \
    ../../Mitra/Utilities.cpp \
    ../src/Setup.cpp ../src/BuildIndex.cpp ../src/LocalBinaryTree.cpp ../src/Search.cpp ../src/Utilities.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
