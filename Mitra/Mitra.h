#ifndef MITRA
#define MITRA

#include <iostream>
#include <sstream>

#include <vector>
#include <string>
#include <tuple>
#include <algorithm>
#include <unordered_map>
#include <stdexcept>
#include <random>                                                           // For random number generation
#include <iomanip>                                                          // For std::fixed and std::setprecision

#include <cryptopp/osrng.h>                                                 // For AutoSeededRandomPool
#include <cryptopp/sha.h>
#include <cryptopp/shake.h>
#include <cryptopp/aes.h>
#include <cryptopp/filters.h>
#include <cryptopp/modes.h>
#include <cryptopp/secblock.h>

#include <rocksdb/db.h>
#include <rocksdb/options.h>

using namespace std;
using namespace CryptoPP;

const int Size_ind = 15;                                                    // Default size of a file identifier (in bytes)
const int Size_val = 16;                                                    // Default size of ind||op, and hence of the mask (in bytes)

/*
 * MITRA never decrypts and never rebuilds a key from bytes: the trapdoor is a one-way PRF
 * evaluation and every stored value is recovered by XOR. So the utility set here is smaller than
 * the one FAST carries, which needs a decryption and a key reconstruction to walk its chain.
 */
void encryptAES(const SecByteBlock &key, const string &plaintext, string &ciphertext);

string xorStrings(const string &str1, const string &str2);
CryptoPP::SecByteBlock generateRandom128BitKey();

string sha256(const string &input);
string hashSHAKE(const string &input, size_t outputLength);

void ind_Padding(string &ind, const int width = Size_ind);                   // Pads a file identifier to `width` bytes with '_'
void ind_Depadding(string &ind);                                            // Strips the trailing '_' padding from a file identifier

string Mitra_Trapdoor(const SecByteBlock &key, const string &keyword);      // t_w, the keyword trapdoor derived from the secret key
string Mitra_Addr(const string &t_w, const int c);                          // G_K(w, c||0), the address of the c-th entry of w in DictW
string Mitra_Mask(const string &t_w, const int c, const int width);         // G_K(w, c||1), the mask of the c-th entry of w in DictW

void Store_FileCnt_DB(rocksdb::DB *map, const string &keyword, const int c);                  // Stores the counter FileCnt[keyword] in a database instance
int Retrive_FileCnt_DB(rocksdb::DB *map, const string &keyword, int &c);                      // Retrieves the counter FileCnt[keyword] if it exists

class Mitra
{
    private:

        SecByteBlock secret_key;

    public:
        struct SetupResult
        {
            SecByteBlock client_sk;
            rocksdb::DB* map1 = nullptr;                                                                // client-side map FileCnt (the client state sigma)
            rocksdb::DB* map2 = nullptr;                                                                // server-side map DictW  (the encrypted database EDB)
        };

        SetupResult Data;

        /*
         * The width of a stored identifier, in bytes. MITRA treats an identifier as opaque bytes and
         * only ever XORs it against a mask, so the width is free to suit the caller: a general DSSE
         * wants room for a document identifier, whereas a scheme storing a bounded integer wants
         * only ceil(log n) bits of it. Every stored value is width_ind + 1 bytes, the extra byte
         * carrying op, and the mask is drawn to match.
         */
        int width_ind = Size_ind;
        int width_val = Size_val;

        void Set_ind_width(const int width)                                                             // Must be set before the first Update, and matched at Search
        {
            width_ind = width;
            width_val = width + 1;
        }

        // Constructor function
        Mitra()
        {
            cout << "SSE MITRA: Begins " << endl;
            secret_key = generateRandom128BitKey();                                                     // Initialising the secret key
        }
        //Destructor function
        ~Mitra()
        {
            delete Data.map1;
            delete Data.map2;
            cout << "SSE MITRA: Ends " << endl;
        }

        SecByteBlock Get_Client_sk()                                                                    // Client can access the secret_key using this function
        {
            return secret_key;
        }

        void Setup(const bool keep_client_state = true);                                    // Declaration of function for Setup Algorithm

        void Update_client(const string &ind, const string &keyword, const bool op, tuple<string, string> &u_token);
        void Update_server(const tuple<string, string> &u_token);

        void Search_client(const string &keyword, vector<string> &TList);                   // Declaration of function for Search protocol
        void Search_server(const vector<string> &TList, vector<string> &F_w);
        void Search_client_unmask(const string &keyword, const vector<string> &F_w, vector<string> &search_result, const SecByteBlock *key = nullptr);

        /*
         * The two entry points below are for a caller that already knows FileCnt[w] and so has no
         * reason to keep it. A static scheme built on MITRA is in exactly that position: it writes a
         * fixed number of entries per keyword at setup and never updates again, so the counter is a
         * constant of the construction rather than state. Supplying it here bypasses the client map
         * altogether, which is what lets such a scheme hold O(1) client state instead of O(|W|).
         *
         * The addresses and masks produced are identical to those of the generic path for the same
         * counter, so an EDB may be built through one and searched through the other.
         */
        /*
         * A caller that keys each instance separately -- Psi derives one key per epoch -- passes that
         * key here; passing nothing uses the key drawn at Setup, which is what Pi does.
         */
        void Update_client_static(const string &ind, const string &keyword, const bool op, const int c, tuple<string, string> &u_token, const SecByteBlock *key = nullptr);
        void Search_client_static(const string &keyword, const int c, vector<string> &TList, const SecByteBlock *key = nullptr);
};

#endif
