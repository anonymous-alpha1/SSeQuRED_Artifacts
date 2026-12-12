/* Update benchmark for MITRA, mirroring Figure 3(c) and Figure 4(c) of Mitra.pdf:
 * update computation time and update communication size, against a variable database size.
 *
 * The paper's claim under test: "the update time of the three schemes is almost unaffected by
 * the size of the database", with Mitra at <= 32 microseconds and <= 56 bytes per update.
 *
 * Following the paper's configuration, |W| is set to one-hundredth of |DB| and the ind/keyword
 * pairs are generated at random.
 */

#include "../Mitra.h"

#include <chrono>
#include <cstdlib>

const vector<int> DB_Sizes = {1000, 10000, 100000, 1000000};                                // |DB| = 10^3 .. 10^6

int main()
{
    cout << fixed << setprecision(3);

    cout << endl;
    cout << "|DB|        |W|        Upd_Client(us)  Upd_Server(us)  Upd_Total(us)   Upd_Comm(B)  EDB(MB)  Sigma(MB)" << endl;
    cout << "---------------------------------------------------------------------------------------------------------" << endl;

    for(const auto &Size_DB : DB_Sizes)
    {
        int Size_KS = Size_DB / 100;                                                        // |W| is one-hundredth of |DB|, as in the paper
        if(Size_KS < 1)
        {
            Size_KS = 1;
        }

        if(system("rm -rf Sigma_map1 Server_map2") != 0)                                    // Every configuration starts from an empty database
        {
            cerr << "Error: could not clear the previous database directories" << endl;
            return 1;
        }

        long long total_uc = 0;
        long long total_us = 0;
        long long total_comm = 0;

        {
            Mitra MITRA_;
            MITRA_.Setup();

            mt19937 gen(12345);                                                             // A fixed seed, so that every configuration sees the same keyword stream
            uniform_int_distribution<> distrib(0, Size_KS - 1);

            for(int i = 0; i < Size_DB; i++)
            {
                string ind = "ID" + to_string(i);
                ind_Padding(ind);
                string keyword = to_string(distrib(gen));

                tuple<string, string> u_token;

                auto u_c0 = chrono::high_resolution_clock::now();
                MITRA_.Update_client(ind, keyword, true, u_token);
                auto u_c1 = chrono::high_resolution_clock::now();

                auto u_s0 = chrono::high_resolution_clock::now();
                MITRA_.Update_server(u_token);
                auto u_s1 = chrono::high_resolution_clock::now();

                total_uc = total_uc + chrono::duration_cast<chrono::nanoseconds>(u_c1 - u_c0).count();
                total_us = total_us + chrono::duration_cast<chrono::nanoseconds>(u_s1 - u_s0).count();

                total_comm = total_comm + get<0>(u_token).size() + get<1>(u_token).size();  // The update token (addr, val) is all that goes on the wire
            }
        }                                                                                   // The destructor closes both database instances

        double avg_uc = (double)total_uc / Size_DB / 1000.0;                                // nanoseconds -> microseconds
        double avg_us = (double)total_us / Size_DB / 1000.0;
        double avg_comm = (double)total_comm / Size_DB;

        double edb_mb = 0.0, sigma_mb = 0.0;
        {
            FILE *p = popen("du -sm Server_map2 2>/dev/null | cut -f1", "r");
            if(p) { if(fscanf(p, "%lf", &edb_mb) != 1) edb_mb = 0.0; pclose(p); }
            p = popen("du -sm Sigma_map1 2>/dev/null | cut -f1", "r");
            if(p) { if(fscanf(p, "%lf", &sigma_mb) != 1) sigma_mb = 0.0; pclose(p); }
        }

        cout << left << setw(12) << Size_DB << setw(11) << Size_KS
             << setw(16) << avg_uc << setw(16) << avg_us << setw(16) << (avg_uc + avg_us)
             << setw(13) << avg_comm << setw(9) << edb_mb << sigma_mb << endl;
    }

    cout << endl;
    return 0;
}
