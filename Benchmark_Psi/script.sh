#!/bin/bash
#
# Head-to-head benchmark of Psi against MoRSE and (RS)^2.
#
# The two binaries are built and then run one after the other, never together: they would contend
# for the machine and spoil each other's timings.

set -e

echo "Cleaning previous binaries and database directories..."
rm -f main_mitra main_rs2
rm -rf Sigma_map1 Server_map2 map1_W map2_T_e map3_T_c

echo "Compiling part 1 (Psi and MoRSE over MITRA)..."
g++ -O2 -o main_mitra main_mitra.cpp \
    ../Mitra/Utilities.cpp ../Mitra/Setup.cpp ../Mitra/Update.cpp ../Mitra/Search.cpp \
    ../Pi/src/Utilities.cpp ../Pi/src/Search.cpp \
    ../Psi/src/Setup.cpp ../Psi/src/Update.cpp ../Psi/src/Search.cpp ../Psi/src/Utilities.cpp \
    ../MoRSE_Mitra/src/BRC.cpp ../MoRSE_Mitra/src/Setup.cpp ../MoRSE_Mitra/src/Update.cpp ../MoRSE_Mitra/src/Search.cpp \
    -lcryptopp -lrocksdb

echo "Compiling part 2 ((RS)^2)..."
g++ -O2 -o main_rs2 main_rs2.cpp \
    ../RS_Square/src/BRC.cpp ../RS_Square/src/Utilities.cpp \
    ../RS_Square/src/Setup.cpp ../RS_Square/src/Update.cpp ../RS_Square/src/Search.cpp \
    -lcryptopp -lrocksdb

echo "Compilation complete."
echo

./main_mitra
rm -rf Sigma_map1 Server_map2

./main_rs2
rm -rf map1_W map2_T_e map3_T_c

echo "Combining the results..."
python3 make_outputs.py

echo "Done."
