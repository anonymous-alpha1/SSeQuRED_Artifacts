/* We are implementing a single-keyword SSE (MITRA) which is a response hiding. The parameters are selected as follows:
 *   1. lambda = 128
 *   2. G = PRF, realised as AES-128 over SHA-256 for the trapdoor, SHA-256 for the address and SHAKE-128 for the mask

 * Citation: J. G. Chamani, D. Papadopoulos, C. Papamanthou and R. Jalili, "New Constructions for Forward and Backward Private
 * Symmetric Searchable Encryption," in Proceedings of the 2018 ACM SIGSAC Conference on Computer and Communications Security,
 * CCS 2018, Toronto, ON, Canada, October 15-19, 2018, pp. 1038-1055, doi: 10.1145/3243734.3243833.
 */

#include "../Mitra.h"

#include <chrono>

#define Size_ID 10
#define Size_KS 10

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Protocol Wrappers %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void Mitra_Update(Mitra &MITRA_, const string &ind, const string &keyword, const bool op)   // One full Update protocol run, client followed by server
{
    string padded_ind = ind;
    ind_Padding(padded_ind);                                                                // ind is padded upto Size_ind bytes, as ind||op must be Size_val bytes

    tuple<string, string> u_token;

    MITRA_.Update_client(padded_ind, keyword, op, u_token);
    MITRA_.Update_server(u_token);
}

void Mitra_Search(Mitra &MITRA_, const string &keyword, vector<string> &search_result, vector<string> &F_w)
{                                                                                           // One full Search protocol run, client, server, then client again
    vector<string> TList;

    MITRA_.Search_client(keyword, TList);
    MITRA_.Search_server(TList, F_w);
    MITRA_.Search_client_unmask(keyword, F_w, search_result);

    for(auto &ind : search_result)                                                          // MITRA returns the stored bytes as they are, so the padding comes off here
    {
        ind_Depadding(ind);
    }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Correctness Self Check %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

int failures = 0;

void report(const string &name, const bool passed, const string &reason)
{
    if(passed)
    {
        cout << "  PASS  " << name << endl;
    }
    else
    {
        cout << "  FAIL  " << name << " : " << reason << endl;
        failures = failures + 1;
    }
}

string show(vector<string> v)                                                               // Renders a result set, order independent, for the failure messages
{
    sort(v.begin(), v.end());

    string out = "{";
    for(size_t i = 0; i < v.size(); ++i)
    {
        out = out + (i == 0 ? "" : ", ") + v[i];
    }
    return out + "}";
}

bool same_set(vector<string> got, vector<string> want)                                      // Compares a search result against the plaintext ground truth
{
    sort(got.begin(), got.end());
    sort(want.begin(), want.end());
    return got == want;
}

void run_self_check(Mitra &MITRA_)
{
    cout << "============================= MITRA: Correctness Self Check =============================" << endl;

    vector<string> res, F_w;

    // 1. Add and search: whatever was added under a keyword comes back, and nothing else.
    for(int i = 0; i < 5; ++i)
    {
        Mitra_Update(MITRA_, "ID" + to_string(i), "kw_add", true);
    }
    Mitra_Search(MITRA_, "kw_add", res, F_w);
    report("add and search", same_set(res, {"ID0", "ID1", "ID2", "ID3", "ID4"}),
           "expected 5 identifiers, got " + show(res));

    // 2. Several entries under one keyword, returned in counter order. MITRA is a multimap, so a
    //    keyword may carry many entries, and a caller is entitled to read meaning into their order
    //    rather than tagging each one. Losing the order here would be silent.
    Mitra_Update(MITRA_, "L7", "kw_pair", true);
    Mitra_Update(MITRA_, "U9", "kw_pair", true);
    Mitra_Search(MITRA_, "kw_pair", res, F_w);
    report("two entries under one keyword, in counter order",
           res.size() == 2 && res[0] == "L7" && res[1] == "U9",
           "expected [L7, U9] in this order, got " + show(res));

    // 3. A keyword that was never updated: the FileCnt lookup misses, and the result is empty.
    Mitra_Search(MITRA_, "kw_absent", res, F_w);
    report("absent keyword returns empty", res.empty() && F_w.empty(),
           "expected an empty result, got " + show(res));

    // 4. A deletion cancels the matching addition.
    Mitra_Update(MITRA_, "ID42", "kw_del", true);
    Mitra_Update(MITRA_, "ID42", "kw_del", false);
    Mitra_Search(MITRA_, "kw_del", res, F_w);
    report("delete cancels add", res.empty(), "expected an empty result, got " + show(res));

    // 5. Adding again after a deletion brings the identifier back.
    Mitra_Update(MITRA_, "ID42", "kw_del", true);
    Mitra_Search(MITRA_, "kw_del", res, F_w);
    report("re-add after delete", same_set(res, {"ID42"}), "expected {ID42}, got " + show(res));

    // 6. Keywords stay disjoint: an update under one never surfaces under another.
    Mitra_Update(MITRA_, "A1", "kw_a", true);
    Mitra_Update(MITRA_, "B1", "kw_b", true);
    Mitra_Search(MITRA_, "kw_a", res, F_w);
    bool disjoint = same_set(res, {"A1"});
    Mitra_Search(MITRA_, "kw_b", res, F_w);
    disjoint = disjoint && same_set(res, {"B1"});
    report("keywords stay disjoint", disjoint, "an identifier surfaced under the wrong keyword");

    // 7. Response hiding: what the server hands back must not be the plaintext ind||op. If any
    //    returned value equalled it, the server would be handling unmasked identifiers, and the
    //    volume-hiding argument that made us choose Mitra for Pi would not hold.
    Mitra_Search(MITRA_, "kw_pair", res, F_w);
    bool hidden = (F_w.size() == 2);
    vector<string> plain = {"L7", "U9"};
    for(size_t i = 0; i < F_w.size() && hidden; ++i)
    {
        string ind_op = plain[i];
        ind_Padding(ind_op);
        ind_op = ind_op + "1";                                                              // ind||op, exactly as it would look before masking
        hidden = (F_w[i] != ind_op);
    }
    report("server never sees an unmasked identifier", hidden,
           "a value returned by the server equalled the plaintext ind||op");

    // 8. Many entries under one keyword. The counter enters the PRF input in decimal, so this
    //    exercises counters of one, two, three and four digits at once. Two inputs of equal total
    //    length agree on the length of their decimal prefix, hence on the counter and on the
    //    domain byte, so no pair (c, b) can collide with a different pair -- checked here.
    vector<string> many;
    for(int i = 0; i < 1000; ++i)
    {
        Mitra_Update(MITRA_, "N" + to_string(i), "kw_many", true);
        many.push_back("N" + to_string(i));
    }
    Mitra_Search(MITRA_, "kw_many", res, F_w);
    report("1000 entries under one keyword, multi-digit counters", same_set(res, many),
           "expected 1000 identifiers, got " + to_string(res.size()));

    cout << "-----------------------------------------------------------------------------------------" << endl;
    if(failures == 0)
    {
        cout << "  All checks passed." << endl;
    }
    else
    {
        cout << "  " << failures << " check(s) failed." << endl;
    }
    cout << endl;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Timed Protocol Runs %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void Mitra_Setup(Mitra &MITRA_)
{
    auto setup_start = chrono::high_resolution_clock::now();
    MITRA_.Setup();                                                                         // Executing a Setup protocol of MITRA
    auto setup_end = chrono::high_resolution_clock::now();

    auto setup_duration = chrono::duration_cast<chrono::microseconds>(setup_end - setup_start).count();
    cout << "The time taken by Setup protocol in MITRA is " << setup_duration << " microsecond" << endl;
}

void Mitra_Update_Timed(Mitra &MITRA_)
{
    bool op = true;

    long long avg_uc = 0;
    long long avg_us = 0;

    for(int i = 0; i < Size_ID; i++)                                                        // File identifiers are stored in the format "IDi____________" of length 15 and keyword of int type "i"
    {
        string ind = "ID" + to_string(i);
        string keyword = to_string(i % Size_KS);
        ind_Padding(ind);                                                                   // ind is the file identifier which is padded string infact including prefix IDi

        tuple<string, string> u_token;

        auto u_c0 = chrono::high_resolution_clock::now();
        MITRA_.Update_client(ind, keyword, op, u_token);                                    // Updating each ind/keyword pair (IDi____________ i) in MITRA
        auto u_c1 = chrono::high_resolution_clock::now();

        auto u_cd = chrono::duration_cast<chrono::microseconds>(u_c1 - u_c0).count();

        auto u_s0 = chrono::high_resolution_clock::now();
        MITRA_.Update_server(u_token);
        auto u_s1 = chrono::high_resolution_clock::now();

        auto u_sd = chrono::duration_cast<chrono::microseconds>(u_s1 - u_s0).count();

        avg_uc = avg_uc + u_cd;
        avg_us = avg_us + u_sd;
    }

    cout << "The avgerage time taken by MITRA Update_Client: " << avg_uc / Size_ID << " microsecond" << endl;
    cout << "The avgerage time taken by MITRA Update_Server: " << avg_us / Size_ID << " microsecond" << endl;
}

void Mitra_Search_Timed(Mitra &MITRA_, const string &search_keyword)
{
    vector<string> TList, F_w, search_result;

    auto s_c0 = chrono::high_resolution_clock::now();
    MITRA_.Search_client(search_keyword, TList);
    auto s_c1 = chrono::high_resolution_clock::now();

    auto s_cd = chrono::duration_cast<chrono::microseconds>(s_c1 - s_c0).count();

    // Sending the search token list to the Server

    auto s_s0 = chrono::high_resolution_clock::now();
    MITRA_.Search_server(TList, F_w);
    auto s_s1 = chrono::high_resolution_clock::now();

    auto s_sd = chrono::duration_cast<chrono::microseconds>(s_s1 - s_s0).count();

    // The server returns the masked values, the client removes the mask

    auto s_u0 = chrono::high_resolution_clock::now();
    MITRA_.Search_client_unmask(search_keyword, F_w, search_result);
    auto s_u1 = chrono::high_resolution_clock::now();

    auto s_ud = chrono::duration_cast<chrono::microseconds>(s_u1 - s_u0).count();

    cout << "Search time for keyword " << search_keyword << " at client side: " << s_cd << " microsecond" << endl;
    cout << "Search time for keyword " << search_keyword << " at Server side: " << s_sd << " microsecond" << endl;
    cout << "Unmask time for keyword " << search_keyword << " at client side: " << s_ud << " microsecond" << endl;

    for(auto &i : search_result)
    {
        cout << i << endl;
    }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% MAIN Function Body %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

int main()
{
    Mitra MITRA_;                                                                           // Instantiating an object of class Mitra

    int expression;                                                                         // Variable to store the user input for selecting the protocol to be executed
    char choice = 'y';                                                                      // Variable to store the user input for selecting the protocol to be executed

    Mitra_Setup(MITRA_);                                                                    // Executing the Setup protocol of MITRA
    cout << "MITRA: Setup is done" << endl;

    run_self_check(MITRA_);                                                                 // Checking the protocols against the plaintext ground truth

    int search_keyword = 0;

    while (choice == 'y' || choice == 'Y')                                                  // Loop to get the user input for selecting the protocol to be executed
    {
        cout << "MITRA: Enter Choice (Update/Search) : (1/2)" << endl;
        cin >> expression;
        switch (expression)                                                                 // Switch case to select the protocol to be executed
        {
            case 1:
                Mitra_Update_Timed(MITRA_);                                                 // Executing the Update protocol of MITRA
                break;

            case 2:
                cout << "Enter the search keyword" << endl;
                cin >> search_keyword;
                Mitra_Search_Timed(MITRA_, to_string(search_keyword));                      // Executing the Search protocol of MITRA
                break;

            default:
                cout << "Not entered correct option " << endl;
        }
        cout << "Do you want to continue? (y/n): ";
        cin >> choice;                                                                      // Getting the user input for selecting the protocol to be executed
    }

    return 0;
}
