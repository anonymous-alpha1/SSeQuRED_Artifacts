#include "Mitra.h"

/*
 * Mitra Search(K, w, sigma; EDB)                                           [Mitra.pdf, Algorithm 3]
 * Client:
 *   1: TList = {}
 *   2: for i = 1 to FileCnt[w] do
 *   3:     T_i = G_K(w, i||0)
 *   4:     TList = TList U {T_i}
 *   5: end for
 *   6: Send TList to the server
 * Server:
 *   7: F_w = {}
 *   8: for i = 1 to TList.size do
 *   9:     F_w = F_w U DictW[TList[i]]
 *  10: end for
 *  11: Send F_w to the client
 * Client:
 *  12: R_w = {}
 *  13: for i = 1 to F_w.size do
 *  14:     (ind||op) = F_w[i] XOR G_K(w, i||1)
 *  15:     R_w = R_w U (ind||op)
 *  16: end for
 *  17: Remove inds that have been deleted from R_w
 *  18: return R_w
 *
 * Note that the server hands back the values of DictW still masked, and the client is the one
 * that removes the mask. This is what makes Mitra response-hiding: the server never handles an
 * unmasked file identifier at any point of the protocol.
 */

void Mitra::Search_client(const string &keyword, vector<string> &TList)
{

    // Client Side

    TList.clear();

    int c = 0;
    int decision;

    decision = Retrive_FileCnt_DB(this->Data.map1, keyword, c);                             // Retrieving the counter FileCnt[keyword] from the database map1 if it exists

    if(decision == 0)
    {
        return;                                                                             // returning the empty search token list
    }

    Search_client_static(keyword, c, TList);                                                // The counter is settled, the rest is the same either way
}

void Mitra::Search_client_static(const string &keyword, const int c, vector<string> &TList, const SecByteBlock *key)
{
    // Client Side, with the counter supplied by the caller rather than read from FileCnt

    TList.clear();

    if(c <= 0)
    {
        return;                                                                             // returning the empty search token list
    }

    const SecByteBlock &k = key ? *key : this->Data.client_sk;

    string t_keyword;
    t_keyword = Mitra_Trapdoor(k, keyword);

    for(int i = 1; i <= c; ++i)
    {
        TList.push_back(Mitra_Addr(t_keyword, i));
    }
}

void Mitra::Search_server(const vector<string> &TList, vector<string> &F_w)
{
    // Server Side

    F_w.clear();

    for(const auto &T_i : TList)
    {
        string e;

        rocksdb::Status status = this->Data.map2->Get(rocksdb::ReadOptions(), T_i, &e);     // size of e is Size_val byte

        if(!status.ok())
        {
            F_w.push_back("");                                                              // An absent entry is still pushed, so that the i-th value stays at the i-th place
        }
        else
        {
            F_w.push_back(e);
        }
    }
}

void Mitra::Search_client_unmask(const string &keyword, const vector<string> &F_w, vector<string> &search_result, const SecByteBlock *key)
{
    // Client Side

    search_result.clear();

    const SecByteBlock &k = key ? *key : this->Data.client_sk;

    string t_keyword;
    t_keyword = Mitra_Trapdoor(k, keyword);

    vector<string> added;                                                                   // The additions, kept in counter order
    unordered_map<string, int> deleted;                                                     // How many times each ind was deleted

    for(size_t i = 0; i < F_w.size(); ++i)
    {
        if((int)F_w[i].size() != this->width_val)                                            // The counter FileCnt[keyword] promised an entry that the server did not return
        {
            cerr << "Error: the entry at position " << (i + 1) << " for the queried keyword is missing" << endl;
            continue;                                                                       // The position is skipped, but the counter i+1 still advances
        }

        string ind_op = xorStrings(F_w[i], Mitra_Mask(t_keyword, i + 1, this->width_val));

        string ind = ind_op.substr(0, this->width_ind);                                     // Extracting ind and op from ind||op
        string op  = ind_op.substr(this->width_ind, 1);

        /* The identifier is handed back exactly as it was stored. MITRA does not know whether those
         * bytes are padded text or a packed integer, so interpreting them is left to the caller.
         */

        if(op == "1")                                                                       // op = add
        {
            added.push_back(ind);
        }
        else                                                                                // op = del, so it cancels an earlier addition of the same ind
        {
            deleted[ind] = deleted[ind] + 1;
        }
    }

    /*
     * The deletions are cancelled in a second pass rather than by scanning the result for every
     * del, which would make the search quadratic in the number of updates for the keyword and
     * break the O(a_w) search that Mitra claims. Walking the additions in counter order also keeps
     * the survivors in counter order, so a caller that stores several entries under one keyword can
     * read meaning into their positions rather than having to tag them.
     */
    search_result.reserve(added.size());

    for(const auto &ind : added)
    {
        auto it = deleted.find(ind);
        if(it != deleted.end() && it->second > 0)
        {
            it->second = it->second - 1;                                                    // This addition is cancelled by one of the deletions
        }
        else
        {
            search_result.push_back(ind);
        }
    }
}
