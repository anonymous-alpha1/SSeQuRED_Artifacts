#include "../src/Psi.h"

#include <chrono>
#include <iomanip>
#include <fstream>

/* Two things are worth measuring about Psi's search, and they pull apart cleanly.
 *
 * Against the width of the range, the cost is flat. Every epoch holds one entry per keyword and a
 * range is answered from the pair of its two terminals, so a range of width one and a range that
 * spans the keyword space cost the same. This is Pi's property, inherited epoch by epoch, and it is
 * what separates Psi from the schemes it is compared against.
 *
 * Against the number of epochs, the cost is linear: two tokens per epoch, every epoch asked. The
 * epoch count is the number of updates divided by the buffer capacity, so this is the price Psi
 * pays for buffering, and the reason B wants to be large.
 */

#define Size_KS     4096                                                    // |W|, the keyword space
#define Reps        200                                                     // Queries timed at each point

// Median, which is what we report: a mean here is at the mercy of one page fault
double median(vector<double> &v)
{
    if(v.empty()) return 0.0;
    sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// One full Search protocol run, timed end to end, with the bytes and tokens it cost
double timed_search(Psi &PSI_, const int a, const int b, long long &comm_B, long long &tokens, long long &answer)
{
    tuple<int, int> range_query = make_tuple(a, b);

    vector<PsiToken> S_add, S_del;
    vector<PsiRes>   R_add, R_del;

    auto t0 = chrono::high_resolution_clock::now();

    PSI_.Search_client(range_query, S_add, S_del);
    PSI_.Search_server(S_add, S_del, R_add, R_del);
    PsiResult result = PSI_.Search_post(range_query, ">=", "<=", R_add, R_del);

    auto t1 = chrono::high_resolution_clock::now();

    comm_B = 0;
    tokens = 0;

    for(const auto &S : {S_add, S_del})
    {
        for(const auto &s : S)
        {
            for(const auto &t : s.stk_a) { comm_B += (long long)t.size(); tokens++; }
            for(const auto &t : s.stk_b) { comm_B += (long long)t.size(); tokens++; }
        }
    }
    for(const auto &R : {R_add, R_del})
    {
        for(const auto &r : R)
        {
            for(const auto &v : r.res_a) { comm_B += (long long)v.size(); }
            for(const auto &v : r.res_b) { comm_B += (long long)v.size(); }
        }
    }

    answer = result.size;

    return chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
}

// Fills a scheme with `updates` additions under capacity B
void load(Psi &PSI_, const int updates)
{
    mt19937 gen(20260908);
    uniform_int_distribution<> value(0, Size_KS - 1);

    for(int i = 0; i < updates; i++)
    {
        vector<tuple<string, string>> u_tokens;
        PSI_.Update_client(true, "ID" + to_string(i), value(gen), u_tokens);
        PSI_.Update_server(u_tokens);
    }
}

/* Untimed queries, to settle the store's caches before anything is measured.
 *
 * This is not a nicety. Timed straight after the load, the first few hundred searches run against a
 * warm write path and come out two to three times faster than the steady state. Sweeping a
 * parameter in one process without this, the early points of the sweep are fast and the late ones
 * slow, and the sweep appears to show a dependence on whatever was varied. Measuring width 1 and
 * width 4095 alternately shows they cost the same; measuring them in order does not.
 */
void warm(Psi &PSI_, mt19937 &gen, const int rounds)
{
    uniform_int_distribution<> kw(0, Size_KS - 1);

    long long comm = 0, tokens = 0, answer = 0;

    for(int q = 0; q < rounds; q++)
    {
        int a = kw(gen), b = kw(gen);
        if(a > b) swap(a, b);
        timed_search(PSI_, a, b, comm, tokens, answer);
    }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

int main()
{
    cout << "============================= PSI: Search Experiment =============================" << endl;

    mt19937 gen(31415);

    // ------------------------------- Search against the width of the range -------------------------------
    {
        if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

        const int B = 5000;
        const int U = 50000;

        Psi PSI_;
        PSI_.Setup(Size_KS, B);
        load(PSI_, U);
        warm(PSI_, gen, 500);

        cout << endl << "  Search against the width of the range   (B = " << B
             << ", " << U << " updates, " << PSI_.Epochs_add() << " epochs)" << endl << endl;

        cout << left << setw(14) << "width" << setw(14) << "search(ms)"
             << setw(12) << "tokens" << setw(13) << "comm(B)" << setw(12) << "answer" << endl;
        cout << string(64, '-') << endl;

        ofstream f("main_search_width.txt");
        f << "range_width,search_ms,tokens,comm_bytes,answer\n";

        const vector<int> Widths = {1, 16, 64, 256, 1024, 2048, 4095};
        const int Rounds = 3;                                               // The widths are revisited, so no width owns a position in the run

        vector<vector<double>> times(Widths.size());
        vector<long long> comm_B(Widths.size(), 0), tok(Widths.size(), 0), ans(Widths.size(), 0);

        for(int r = 0; r < Rounds; r++)
        {
            for(size_t i = 0; i < Widths.size(); i++)
            {
                uniform_int_distribution<> start(0, Size_KS - 1 - Widths[i]);

                long long comm = 0, tokens = 0, answer = 0;

                for(int q = 0; q < Reps; q++)
                {
                    int a = start(gen);
                    times[i].push_back(timed_search(PSI_, a, a + Widths[i], comm, tokens, answer));
                    ans[i] = ans[i] + answer;
                }

                comm_B[i] = comm;
                tok[i]    = tokens;
            }
        }

        for(size_t i = 0; i < Widths.size(); i++)
        {
            double ms = median(times[i]);

            cout << left << fixed << setw(14) << Widths[i]
                 << setw(14) << setprecision(4) << ms
                 << setw(12) << tok[i]
                 << setw(13) << comm_B[i]
                 << setw(12) << ans[i] / (Reps * Rounds) << endl;

            f << Widths[i] << "," << ms << "," << tok[i] << "," << comm_B[i] << ","
              << ans[i] / (Reps * Rounds) << "\n";
        }
    }

    // ------------------------------- Search against the number of epochs -------------------------------
    {
        const int B = 2000;

        cout << endl << "  Search against the number of epochs   (B = " << B << ")" << endl << endl;

        cout << left << setw(14) << "updates" << setw(11) << "epochs" << setw(14) << "search(ms)"
             << setw(12) << "tokens" << setw(13) << "comm(B)" << setw(16) << "us/epoch" << endl;
        cout << string(80, '-') << endl;

        ofstream f("main_search_epochs.txt");
        f << "updates,epochs,search_ms,tokens,comm_bytes,us_per_epoch\n";

        const vector<int> Loads = {4000, 10000, 20000, 40000, 60000, 80000, 100000};

        for(int U : Loads)
        {
            if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

            Psi PSI_;
            PSI_.Setup(Size_KS, B);
            load(PSI_, U);
            warm(PSI_, gen, 500);

            uniform_int_distribution<> kw(0, Size_KS - 1);

            vector<double> times;
            long long comm = 0, tokens = 0, answer = 0;

            for(int q = 0; q < Reps; q++)
            {
                int a = kw(gen), b = kw(gen);
                if(a > b) swap(a, b);
                times.push_back(timed_search(PSI_, a, b, comm, tokens, answer));
            }

            int    epochs = PSI_.Epochs_add() + PSI_.Epochs_del();
            double ms     = median(times);

            cout << left << fixed << setw(14) << U
                 << setw(11) << epochs
                 << setw(14) << setprecision(4) << ms
                 << setw(12) << tokens
                 << setw(13) << comm
                 << setw(16) << setprecision(2) << (epochs ? ms * 1000.0 / epochs : 0.0) << endl;

            f << U << "," << epochs << "," << ms << "," << tokens << "," << comm << ","
              << (epochs ? ms * 1000.0 / epochs : 0.0) << "\n";
        }
    }

    cout << string(80, '-') << endl;
    cout << "  |W| = " << Size_KS << ", medians over " << Reps << " queries." << endl << endl;

    return 0;
}
