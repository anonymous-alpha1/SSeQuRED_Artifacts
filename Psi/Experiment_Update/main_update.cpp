#include "../src/Psi.h"

#include <chrono>
#include <iomanip>
#include <fstream>

/* Psi's update cost is governed entirely by the buffer capacity B. An update is free B-1 times out
 * of B and costs one whole epoch on the B-th, and an epoch is m entries whatever it holds, because
 * every keyword of the space is written whether that buffer touched it or not. So the amortised
 * cost of an update is m/B entries, and B is the knob that sets it.
 *
 * That gives a sharp design rule, which this experiment is meant to show: B must be a substantial
 * fraction of the keyword space, or the index grows faster than the update stream that fills it.
 * At B = m an update costs one entry, which is what a per-update scheme pays; below that Psi pays
 * more, above it Psi pays less.
 */

#define Size_KS     4096                                                    // |W|, the keyword space
#define Size_UPD    100000                                                  // Updates applied in each run

// The logical size of the index: what the client actually sent, without RocksDB's own overhead
long long edb_logical_bytes(rocksdb::DB *db, long long &entries)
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
    cout << "============================= PSI: Update Experiment =============================" << endl;

    /* The buffer is swept against the keyword space rather than against round numbers, because
     * m/B is the quantity that decides the cost and B = m is where an update comes to cost the one
     * entry a per-update scheme would pay. The crossover is the point of the table.
     */
    const vector<int> Capacities = {Size_KS / 8, Size_KS / 4, Size_KS / 2, Size_KS, 2 * Size_KS, 4 * Size_KS};

    cout << left
         << setw(9)  << "B"
         << setw(8)  << "B/m"
         << setw(9)  << "epochs"
         << setw(14) << "upd(us)"
         << setw(14) << "offload(ms)"
         << setw(13) << "entries"
         << setw(15) << "entries/upd"
         << setw(13) << "index(MB)"
         << setw(13) << "client(KB)" << endl;
    cout << string(108, '-') << endl;

    ofstream f("main_update.txt");
    f << "buffer_capacity,B_over_m,epochs,update_us,offload_ms,entries,entries_per_update,index_MB,client_KB\n";

    for(int B : Capacities)
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        Psi PSI_;
        PSI_.Setup(Size_KS, B);

        mt19937 gen(20260908);                                              // A fixed seed, so a run can be reproduced
        uniform_int_distribution<> value(0, Size_KS - 1);

        long long offload_ns = 0;                                           // Time spent building and shipping epochs
        long long total_ns   = 0;
        long long peak_buff  = 0;                                           // Largest the buffer ever grew, which is what the client must hold

        for(int i = 0; i < Size_UPD; i++)
        {
            string ind = "ID" + to_string(i);
            int    w   = value(gen);

            vector<tuple<string, string>> u_tokens;

            auto t0 = chrono::high_resolution_clock::now();
            PSI_.Update_client(true, ind, w, u_tokens);
            auto t1 = chrono::high_resolution_clock::now();

            PSI_.Update_server(u_tokens);
            auto t2 = chrono::high_resolution_clock::now();

            total_ns = total_ns + chrono::duration_cast<chrono::nanoseconds>(t2 - t0).count();

            if(!u_tokens.empty())                                           // This update triggered an offload
            {
                offload_ns = offload_ns + chrono::duration_cast<chrono::nanoseconds>(t2 - t0).count();
            }

            long long held = PSI_.Buffered_add() + PSI_.Buffered_del();
            if(held > peak_buff)
            {
                peak_buff = held;
            }
        }

        /* The client holds the key, two epoch counters and the buffer. Only the buffer grows, at an
         * identifier and a keyword per pending update, so what the client must be able to hold is
         * the largest the buffer ever became -- not what happens to be left in it at the end, which
         * is U mod B and says nothing about B.
         */
        double client_KB = peak_buff * (16.0 + 4.0) / 1024.0;

        /* Upload what the run left buffered, so that the index measured below holds every update
         * rather than all but the last partial buffer. This is outside the timing.
         */
        vector<tuple<string, string>> u_tokens;
        PSI_.Flush(u_tokens);
        PSI_.Update_server(u_tokens);

        long long entries = 0;
        long long bytes   = edb_logical_bytes(PSI_.Sigma().Data.map2, entries);

        int epochs = PSI_.Epochs_add() + PSI_.Epochs_del();

        double upd_us     = (total_ns / 1e3) / Size_UPD;
        double offload_ms = epochs ? (offload_ns / 1e6) / epochs : 0.0;
        double per_upd    = (double)entries / Size_UPD;
        double index_MB   = bytes / (1024.0 * 1024.0);

        cout << left << fixed
             << setw(9)  << B
             << setw(8)  << setprecision(3) << (double)B / Size_KS
             << setw(9)  << epochs
             << setw(14) << setprecision(3) << upd_us
             << setw(14) << setprecision(3) << offload_ms
             << setw(13) << entries
             << setw(15) << setprecision(3) << per_upd
             << setw(13) << setprecision(2) << index_MB
             << setw(13) << setprecision(1) << client_KB << endl;

        f << B << "," << (double)B / Size_KS << "," << epochs << "," << upd_us << "," << offload_ms
          << "," << entries << "," << per_upd << "," << index_MB << "," << client_KB << "\n";
    }

    cout << string(108, '-') << endl;
    cout << "  |W| = " << Size_KS << ", " << Size_UPD << " updates per run, buffer flushed before"
         << " the index is measured." << endl;
    cout << "  entries/upd tracks m/B: an update costs one entry at B = m, and proportionally"  << endl;
    cout << "  more below it. That crossover is where Psi starts writing less per update than a"  << endl;
    cout << "  scheme that ships every update as it happens." << endl << endl;

    return 0;
}
