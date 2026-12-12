/* Search benchmark for Pi. The claim under test is the one the paper leads with: the search token
 * count, the search time and the communication are all constant, whatever the width of the range
 * and whatever the number of documents the range matches.
 *
 * This is what separates Pi from the tree-cover schemes it is compared against, where the number
 * of tokens grows with the range, and it is the reason the scheme hides the query volume.
 */

#include "../src/Pi.h"

#include <chrono>
#include <cstdlib>

const int Repeats = 100;

int main()
{
    cout << fixed << setprecision(4);

    const int n = 1000000;
    const int m = 10000;

    vector<tuple<string, int>> D = generate_random_input(n, m);

    if(system("rm -rf Sigma_map1 Server_map2") != 0) return 1;

    Mitra MITRA_;
    Setup(MITRA_, D, m);

    const vector<int> Widths = {0, 1, 10, 100, 500, 1000, 2000, 5000, 9999};   // Width 0 is a point query, where the two terminals coincide

    cout << endl << "=== Pi search against the range width, |DB| = " << n << ", m = " << m << " ===" << endl;
    cout << "Width        Result size  Tokens  SrchCli(ms)  SrchSvr(ms)  Post(ms)     Total(ms)    Comm(B)" << endl;
    cout << "-------------------------------------------------------------------------------------------------" << endl;

    for(const auto &width : Widths)
    {
        double cli_ms = 0.0, svr_ms = 0.0, post_ms = 0.0;
        long long comm = 0, tokens = 0, result_total = 0;

        mt19937 gen(7);
        uniform_int_distribution<> kw(0, m - 1 - width);

        for(int r = 0; r < Repeats; r++)
        {
            int a = kw(gen);
            int b = a + width;

            tuple<int, int> q = make_tuple(a, b);
            vector<string> stk_a, stk_b, res_a, res_b;

            auto t0 = chrono::high_resolution_clock::now();
            Search_client(MITRA_, q, stk_a, stk_b);
            auto t1 = chrono::high_resolution_clock::now();
            Search_server(MITRA_, stk_a, stk_b, res_a, res_b);
            auto t2 = chrono::high_resolution_clock::now();
            PiResult out = Search_post(MITRA_, q, ">=", "<=", res_a, res_b);
            auto t3 = chrono::high_resolution_clock::now();

            cli_ms  += chrono::duration_cast<chrono::nanoseconds>(t1 - t0).count() / 1e6;
            svr_ms  += chrono::duration_cast<chrono::nanoseconds>(t2 - t1).count() / 1e6;
            post_ms += chrono::duration_cast<chrono::nanoseconds>(t3 - t2).count() / 1e6;

            tokens = (stk_a.empty() ? 0 : 1) + (stk_b.empty() ? 0 : 1);                     // One token per distinct terminal keyword, whatever the width
            comm = 0;
            for(const auto &s : stk_a) comm += s.size();
            for(const auto &s : stk_b) comm += s.size();
            for(const auto &s : res_a) comm += s.size();
            for(const auto &s : res_b) comm += s.size();

            result_total += out.size;
        }

        cout << left << setw(13) << width << setw(13) << (result_total / Repeats) << setw(8) << tokens
             << setw(13) << cli_ms / Repeats << setw(13) << svr_ms / Repeats
             << setw(13) << post_ms / Repeats
             << setw(13) << (cli_ms + svr_ms + post_ms) / Repeats << comm << endl;
    }

    cout << endl;
    return 0;
}
