#!/bin/bash

# =================== CLEANUP ===================
echo "Cleaning previous binaries and database directories..."
rm -f main_final
rm -rf Server_map Sigma_map1 Server_map2
mkdir -p results

# =================== COMPILATION ===================
echo "Compiling source files..."
g++ -O2 -o main_final main_final.cpp \
    ../Mitra/Utilities.cpp ../Mitra/Setup.cpp ../Mitra/Update.cpp ../Mitra/Search.cpp \
    ../VH_RSSE/src/Setup.cpp ../VH_RSSE/src/BuildIndex.cpp ../VH_RSSE/src/LocalBinaryTree.cpp \
    ../VH_RSSE/src/Search.cpp ../VH_RSSE/src/Utilities.cpp \
    ../Pi/src/Setup.cpp ../Pi/src/Search.cpp ../Pi/src/Utilities.cpp \
    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Recompilation complete."
