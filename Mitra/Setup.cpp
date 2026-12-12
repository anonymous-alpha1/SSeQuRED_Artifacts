#include "Mitra.h"

/*
 * Mitra Setup(lambda)                                                      [Mitra.pdf, Algorithm 1]
 *   1: K <- Gen(1^lambda)
 *   2: FileCnt, DictW <- empty map
 *   3: sigma <- FileCnt
 *   4: EDB   <- DictW
 *   5: Send EDB to the server
 */

void Mitra::Setup(const bool keep_client_state)
{

    // Step 1: Get the 128-bit random secret key using the Mitra public function Get_Client_sk()
    this->Data.client_sk = Get_Client_sk();

    // Step 2: Initialize the RocksDB database instances (map1, map2)
    rocksdb::Options options;
    options.create_if_missing = true;

    if(keep_client_state)                                                                   // A caller that supplies its own counters keeps no client state, so map1 is never opened
    {
        rocksdb::DB* db1;                                                                   // FileCnt: the client state sigma
        rocksdb::Status status1 = rocksdb::DB::Open(options, "Sigma_map1", &db1);
        if (!status1.ok())
        {
            cerr << "Error opening RocksDB for map1: " << status1.ToString() << endl;
            exit(1);
        }

        this->Data.map1 = db1;
    }

    rocksdb::DB* db2;                                                                       // DictW: the encrypted database EDB
    rocksdb::Status status2 = rocksdb::DB::Open(options, "Server_map2", &db2);
    if (!status2.ok())
    {
        cerr << "Error opening RocksDB for map2: " << status2.ToString() << endl;
        exit(1);
    }

    this->Data.map2 = db2;

    cout << " MITRA: Setup Ends Here;" << endl;

};
