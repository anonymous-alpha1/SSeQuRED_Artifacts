#include "VH_RSSE.h"

/*
 * VH-RSSE Setup(lambda, V)                                                 [Liu et al., Algorithm 2]
 *   1: Initialize L (L >= max{lambda, V}), K <- {0,1}^lambda
 *   2: Initialize two hash functions H_1, H_2 and a PRF F
 *   3: Initialize an empty map EDB, a binary tree BT
 *   4: Return (L, K, EDB, BT, H_1, H_2, F)
 *
 * Defect (k): line 4 of the paper returns H_2 twice. Harmless typo.
 *
 * L is both the bitmap length and the capacity of a subrange, so it must be at least the largest
 * keyword volume V -- a single keyword's identifier set has to fit inside one subrange. That is
 * where VH-RSSE's per-keyword cost comes from: every keyword stores L bits, however few documents
 * it actually matches.
 */

void VH::Setup(const int lambda, const int V)
{
    // Client Side

    this->Data.client_sk = Get_Client_sk();

    this->L = (lambda > V) ? lambda : V;                                                    // L >= max{lambda, V}

    rocksdb::Options options;
    options.create_if_missing = true;

    rocksdb::DB* db;                                                                        // EDB, the encrypted inverted index
    rocksdb::Status status = rocksdb::DB::Open(options, "Server_map", &db);
    if (!status.ok())
    {
        cerr << "Error opening RocksDB for EDB: " << status.ToString() << endl;
        exit(1);
    }

    this->Data.map = db;

    cout << " VH-RSSE: Setup Ends Here; bitmap length L = " << this->L << endl;
}
