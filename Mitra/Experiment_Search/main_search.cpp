/* Search benchmark for MITRA, mirroring Figure 3(a), 3(b), 4(a) and 4(b) of Mitra.pdf:
 * search computation time and search communication size, against a variable result size and
 * against a variable database size.
 *
 * The paper's claims under test: the search time "growth is strongly linear ... when the result
 * size grows, whereas it remains visibly unaffected by changes in the database size", and the
 * communication "grows linearly with result size and is unaffected by the database size".
 *
 * Following the paper's configuration, |W| is one-hundredth of |DB|, the ind/keyword pairs are
 * generated at random, 10% of the entries of the queried keyword are deleted before searching,
 * and every measurement is the average of 10 repetitions.
 */

#include "../Mitra.h"

#include <chrono>
#include <cstdlib>

const int Repeats = 10;                                                                     // Every experiment is repeated x10 and the average is reported

struct Timing
{
    double client_us = 0.0;                                                                 // Building TList
    double server_us = 0.0;                                                                 // Looking up DictW
    double unmask_us = 0.0;                                                                 // Removing the masks and cancelling the deletions
    double comm_B    = 0.0;                                                                 // |TList| addresses sent, |F_w| masked values received
    size_t result    = 0;
};

// Populates one keyword with R additions followed by 10% deletions, so that the result size is 0.9R
void populate_probe(Mitra &MITRA_, const string &keyword, const int R)
{
    tuple<string, string> u_token;

    for(int i = 0; i < R; i++)
    {
        string ind = "P" + to_string(i);
        ind_Padding(ind);
        MITRA_.Update_client(ind, keyword, true, u_token);
        MITRA_.Update_server(u_token);
    }

    for(int i = 0; i < R / 10; i++)                                                         // Deleting 10% of the entries of the queried keyword
    {
        string ind = "P" + to_string(i);
        ind_Padding(ind);
        MITRA_.Update_client(ind, keyword, false, u_token);
        MITRA_.Update_server(u_token);
    }
}

Timing measure_search(Mitra &MITRA_, const string &keyword)
{
    Timing t;

    for(int r = 0; r < Repeats; r++)
    {
        vector<string> TList, F_w, search_result;

        auto c0 = chrono::high_resolution_clock::now();
        MITRA_.Search_client(keyword, TList);
        auto c1 = chrono::high_resolution_clock::now();

        auto s0 = chrono::high_resolution_clock::now();
        MITRA_.Search_server(TList, F_w);
        auto s1 = chrono::high_resolution_clock::now();

        auto u0 = chrono::high_resolution_clock::now();
        MITRA_.Search_client_unmask(keyword, F_w, search_result);
        auto u1 = chrono::high_resolution_clock::now();

        t.client_us += chrono::duration_cast<chrono::nanoseconds>(c1 - c0).count() / 1000.0;
        t.server_us += chrono::duration_cast<chrono::nanoseconds>(s1 - s0).count() / 1000.0;
        t.unmask_us += chrono::duration_cast<chrono::nanoseconds>(u1 - u0).count() / 1000.0;

        size_t sent = 0, recv = 0;
        for(const auto &a : TList) sent += a.size();
        for(const auto &v : F_w)   recv += v.size();
        t.comm_B += (double)(sent + recv);

        t.result = search_result.size();
    }

    t.client_us /= Repeats;
    t.server_us /= Repeats;
    t.unmask_us /= Repeats;
    t.comm_B    /= Repeats;

    return t;
}

// Fills the database with Size_fill random ind/keyword pairs drawn from a keyword space of Size_KS
void populate_random(Mitra &MITRA_, const int Size_fill, const int Size_KS)
{
    mt19937 gen(12345);
    uniform_int_distribution<> distrib(0, Size_KS - 1);
    tuple<string, string> u_token;

    for(int i = 0; i < Size_fill; i++)
    {
        string ind = "ID" + to_string(i);
        ind_Padding(ind);
        MITRA_.Update_client(ind, "w" + to_string(distrib(gen)), true, u_token);
        MITRA_.Update_server(u_token);
    }
}

void print_row(const string &label, const Timing &t)
{
    cout << left << setw(14) << label << setw(12) << t.result
         << setw(15) << t.client_us << setw(15) << t.server_us << setw(15) << t.unmask_us
         << setw(15) << (t.client_us + t.server_us + t.unmask_us)
         << t.comm_B / 1024.0 << endl;
}

int main()
{
    cout << fixed << setprecision(3);

    // ---------------- Figure 3(a) / 4(a): variable result size, |DB| fixed at 10^6 ----------------

    const vector<int> Result_Sizes = {10, 100, 1000, 10000, 100000};

    cout << endl << "=== Search vs result size, |DB| = 10^6, |W| = 10^4 ===" << endl;
    cout << "ResultSize    Returned    Client(us)     Server(us)     Unmask(us)     Total(us)      Comm(KB)" << endl;
    cout << "-------------------------------------------------------------------------------------------------" << endl;

    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        Mitra MITRA_;
        MITRA_.Setup();

        int probe_total = 0;
        for(const auto &R : Result_Sizes) probe_total += R;

        populate_random(MITRA_, 1000000 - probe_total, 10000);                              // The probe keywords are counted inside the 10^6 budget

        for(const auto &R : Result_Sizes)
        {
            populate_probe(MITRA_, "probe" + to_string(R), R);
        }

        for(const auto &R : Result_Sizes)
        {
            Timing t = measure_search(MITRA_, "probe" + to_string(R));
            print_row(to_string(R), t);
        }
    }

    // ---------------- Figure 3(b) / 4(b): variable |DB|, result size fixed at 1000 ----------------

    const vector<int> DB_Sizes = {10000, 100000, 1000000};
    const int Fixed_R = 1000;

    cout << endl << "=== Search vs |DB|, result size fixed at " << Fixed_R << " ===" << endl;
    cout << "|DB|          Returned    Client(us)     Server(us)     Unmask(us)     Total(us)      Comm(KB)" << endl;
    cout << "-------------------------------------------------------------------------------------------------" << endl;

    for(const auto &Size_DB : DB_Sizes)
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        Mitra MITRA_;
        MITRA_.Setup();

        populate_random(MITRA_, Size_DB - Fixed_R, Size_DB / 100);
        populate_probe(MITRA_, "probe", Fixed_R);

        Timing t = measure_search(MITRA_, "probe");
        print_row(to_string(Size_DB), t);
    }

    cout << endl;
    return 0;
}
