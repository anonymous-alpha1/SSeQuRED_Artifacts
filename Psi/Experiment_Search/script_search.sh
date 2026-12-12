#!/bin/bash

rm -f main_search
rm -rf Sigma_map1 Server_map2

g++ -O2 -o main_search main_search.cpp \
                    ../../Mitra/Utilities.cpp \
                    ../../Mitra/Setup.cpp \
                    ../../Mitra/Update.cpp \
                    ../../Mitra/Search.cpp \
                    ../../Pi/src/Utilities.cpp \
                    ../../Pi/src/Search.cpp \
                    ../src/Setup.cpp \
                    ../src/Update.cpp \
                    ../src/Search.cpp \
                    ../src/Utilities.cpp \
                    -lcryptopp -lrocksdb

if [ $? -ne 0 ]; then
    echo "Compilation failed. Exiting."
    exit 1
fi

echo "Compilation completed."
