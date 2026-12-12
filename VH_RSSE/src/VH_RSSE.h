#ifndef VH_RSSE
#define VH_RSSE

/*
 * VH-RSSE, the volume-hiding range SSE of Liu et al., IEEE TDSC 21(4), 2024, implemented so that it
 * can be compared against Pi on equal terms.
 *
 * The published pseudocode does not run as written. Every departure from it is marked in the
 * sources with a label (a)-(j), described where it is applied: (a)-(f) in BuildIndex.cpp, (g)-(h)
 * in Search.cpp and (i)-(j) in LocalBinaryTree.cpp.
 *
 * MITRA's header is included for its cryptographic helpers only -- sha256, hashSHAKE, encryptAES,
 * xorStrings -- and not for the MITRA scheme, which plays no part here. Driving both schemes from
 * one set of primitives is what makes the comparison fair: any difference in the measurements comes
 * from the construction rather than from the choice of hash or cipher.
 */
#include "../../Mitra/Mitra.h"

#include <map>
#include <climits>

// One subrange C^(ct) of the collection C
struct Subrange
{
    int size;                                                                               // nu, the number of documents in the subrange
    int offset;                                                                             // phi, the position of the subrange in the global document order
    int lo;                                                                                 // Index into the client's keyword array of the first keyword of the subrange
    int hi;                                                                                 // Index into the client's keyword array of the last keyword of the subrange
    int min;                                                                                // C^(ct)_min
    int max;                                                                                // C^(ct)_max
};

// The answer to a range query, as a run of consecutive positions of the globally ordered collection
struct VHResult
{
    long long start;
    long long end;
    long long size;
};

// Bitmap helpers. A bitmap is L bits packed MSB-first into ceil(L/8) bytes.
int bitmap_bytes(const int L);
string prefix_bitmap(const int s, const int L);                                             // 1^s || 0^(L-s)
int bitmap_popcount(const string &bs);
bool bitmap_run(const string &bs, int &first, int &last);                                   // The set bits of every bitmap here form one run

vector<tuple<string, int>> generate_collection(const int n, const int m);
int max_volume(const vector<tuple<string, int>> &D);                                        // V = max{|DB(w)|}, which lower-bounds L

class VH
{
    private:

        SecByteBlock secret_key;

    public:
        struct SetupResult
        {
            SecByteBlock client_sk;
            rocksdb::DB* map = nullptr;                                                      // The encrypted database EDB
        };

        SetupResult Data;

        int L = 0;                                                                           // Bitmap length, L >= max{lambda, V}

        // Client-side state: the keyword array, the subrange collection, and the local binary tree
        vector<int> v;                                                                       // The distinct keyword values, ascending
        vector<Subrange> C;
        vector<pair<int, int>> BT;                                                           // Complete binary tree over C, node i has children 2i and 2i+1
        int leaves = 0;

        VH()
        {
            cout << "SSE VH-RSSE: Begins " << endl;
            secret_key = generateRandom128BitKey();
        }
        ~VH()
        {
            delete Data.map;
            cout << "SSE VH-RSSE: Ends " << endl;
        }

        SecByteBlock Get_Client_sk()
        {
            return secret_key;
        }

        void Setup(const int lambda, const int V);                                           // Algorithm 2
        void BuildIndex(const vector<tuple<string, int>> &D);                                // Algorithm 3, with corrections (a)-(f)

        void BuildTree();                                                                    // Algorithm 1, BinaryTree.BuildTree
        int  Descend(const int value) const;                                                 // The tree descent shared by both endpoints
        void LocalSearch(const int v_l, const int v_r, int &lo_idx, int &hi_idx) const;       // Algorithm 1, BinaryTree.LocalSearch

        void Search_client(const int v_l, const int v_r, vector<string> &ST, vector<int> &V_kw) const;
        void Search_server(const vector<string> &ST, vector<string> &RS) const;
        VHResult Search_post(const int v_l, const int v_r, const vector<int> &V_kw, const vector<string> &RS,
                             vector<pair<string, int>> &I_RS) const;

        long long client_storage_bytes() const;                                              // What the client must keep after BuildIndex
};

#endif
