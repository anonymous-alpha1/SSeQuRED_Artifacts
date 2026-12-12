#include "../src/MoRSE_Mitra.h"

#include <chrono>
#include <iomanip>
#include <fstream>

/* MoRSE's update cost is fixed by the keyword space and nothing else: a document is written under
 * every node of its root-to-leaf path, so log|W| + 1 entries per update, every update, with no
 * amortisation and no tuning knob. That is the quantity to put beside Psi's m/B.
 *
 * The parameters match Psi's Experiment_Update so the two tables can be read against each other.
 */

#define Size_UPD    100000                                                  // Updates applied in each run

// The logical size of a store: what was actually written, without RocksDB's own overhead
long long logical_bytes(rocksdb::DB *db, long long &entries)
{
    long long bytes = 0;
    entries = 0;

    rocksdb::Iterator *it = db->NewIterator(rocksdb::ReadOptions());
    for(it->SeekToFirst(); it->Valid(); it->Next())
    {
        entries++;
        bytes = bytes + (long long)it->key().size() + (long long)it->value().size();
    }
    delete it;

    return bytes;
}

int main()
{
    cout << "======================= MoRSE on MITRA: Update Experiment =======================" << endl;

    const vector<int> Heights = {8, 9, 10, 11, 12, 13};                     // |W| = 2^m

    cout << left
         << setw(7)  << "m"
         << setw(10) << "|W|"
         << setw(14) << "upd(us)"
         << setw(13) << "entries"
         << setw(15) << "entries/upd"
         << setw(13) << "index(MB)"
         << setw(13) << "client(KB)" << endl;
    cout << string(85, '-') << endl;

    ofstream f("main_update.txt");
    f << "m,keyword_space,update_us,entries,entries_per_update,index_MB,client_KB\n";

    for(int m : Heights)
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        int span = 1 << m;

        Mitra MITRA_;
        MoRSE_Setup(MITRA_);

        mt19937 gen(20260908);                                              // A fixed seed, so a run can be reproduced
        uniform_int_distribution<> value(0, span - 1);

        long long total_ns = 0;

        for(int i = 0; i < Size_UPD; i++)
        {
            string ind = "ID" + to_string(i);
            int    w   = value(gen);

            vector<tuple<string, string>> u_tokens;

            auto t0 = chrono::high_resolution_clock::now();
            MoRSE_Update_client(MITRA_, true, w, ind, m, u_tokens);
            MoRSE_Update_server(MITRA_, u_tokens);
            auto t1 = chrono::high_resolution_clock::now();

            total_ns = total_ns + chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count();
        }

        long long entries = 0, counters = 0;
        long long bytes   = logical_bytes(MITRA_.Data.map2, entries);
        long long c_bytes = logical_bytes(MITRA_.Data.map1, counters);

        double upd_us   = (total_ns / 1e3) / Size_UPD;
        double per_upd  = (double)entries / Size_UPD;
        double index_MB = bytes / (1024.0 * 1024.0);
        double client_KB = c_bytes / 1024.0;

        cout << left << fixed
             << setw(7)  << m
             << setw(10) << span
             << setw(14) << setprecision(3) << upd_us
             << setw(13) << entries
             << setw(15) << setprecision(3) << per_upd
             << setw(13) << setprecision(2) << index_MB
             << setw(13) << setprecision(1) << client_KB << endl;

        f << m << "," << span << "," << upd_us << "," << entries << "," << per_upd << ","
          << index_MB << "," << client_KB << "\n";
    }

    cout << string(85, '-') << endl;
    cout << "  " << Size_UPD << " updates per run. entries/upd is m+1, the nodes of one"  << endl;
    cout << "  root-to-leaf path: fixed by the keyword space, with nothing to tune."  << endl;
    cout << "  client is MITRA's counter per node, which is what MoRSE stores where Psi"  << endl;
    cout << "  stores a buffer." << endl << endl;

    return 0;
}
