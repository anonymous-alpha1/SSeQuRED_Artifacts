#include "Mitra.h"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Utitlites: Functions and their Definitions %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

void ind_Padding(string &ind, const int width)                                              // Function to pad a file identifier upto `width` bytes
{
    int padding_size = width - (int)ind.size();
    if(padding_size < 0)
    {
        cerr << "Prefix exceeds the target size for ID" << endl;
        return;
    }
    ind = ind + string(padding_size, '_');
}

void ind_Depadding(string &ind)                                                             // Function to strip the trailing '_' padding from a file identifier
{
    size_t pos = ind.find_last_not_of('_');
    if(pos != string::npos)
    {
        ind.erase(pos + 1);                                                                 // Keep the characters upto the last non-'_'
    }
    else
    {
        ind.clear();                                                                        // All the characters were '_'
    }
}

/*
 * The pseudorandom function G of Mitra is realised here in three steps. The keyword is first
 * mapped to a trapdoor t_w = AES_K(SHA256(w)), which is the only place the secret key enters.
 * The address and the mask of the c-th entry of w are then derived from t_w and the counter c,
 * separated by a trailing domain byte, giving G_K(w, c||0) and G_K(w, c||1) respectively.
 *
 * The decimal encoding of c is unambiguous here: two inputs of equal total length agree on the
 * length of their decimal prefix, hence on c, hence on the domain byte. So no pair (c, b) can
 * collide with a different pair (c', b').
 */

string Mitra_Trapdoor(const SecByteBlock &key, const string &keyword)                       // t_w = AES_K(SHA256(w)), of size 32 bytes
{
    string t_w;
    encryptAES(key, sha256(keyword), t_w);
    return t_w;
}

string Mitra_Addr(const string &t_w, const int c)                                           // G_K(w, c||0), of size 32 bytes
{
    return sha256(t_w + to_string(c) + "0");
}

string Mitra_Mask(const string &t_w, const int c, const int width)                          // G_K(w, c||1), of size `width` bytes
{
    return hashSHAKE(t_w + to_string(c) + "1", width);
}

void Store_FileCnt_DB(rocksdb::DB *map, const string &keyword, const int c)                 // Function to store the counter FileCnt[keyword] in a Map corresponding to keyword
{
    if(!map)
    {
        cerr << "Error: Database is not initialised !" << endl;
        return;
    }

    // Store in RocksDB
    rocksdb::Status status = map->Put(rocksdb::WriteOptions(), keyword, to_string(c));
    if(!status.ok())
    {
        cerr << "Error storing the counter in RocksDB: " << status.ToString() << endl;
    }
}

int Retrive_FileCnt_DB(rocksdb::DB *map, const string &keyword, int &c)                     // Function to retrieve the stored counter FileCnt[keyword] in a Map corresponding to keyword
{
    if(!map)
    {
        cerr << "Error: Database is not initialised !" << endl;
        return 0;
    }

    string value;
    rocksdb::Status status = map->Get(rocksdb::ReadOptions(), keyword, &value);
    if(!status.ok())
    {
        return 0;                                                                           // 0: There is no counter stored corresponding to the keyword
    }

    try
    {
        c = stoi(value);                                                                    // Converting the stored string back into the int c
    }
    catch (const exception &e)
    {
        cerr << "Error converting the counter to integer: " << e.what() << endl;
        return 0;
    }
    return 1;                                                                               // 1: There is a counter stored corresponding to the queried keyword
}


void encryptAES(const SecByteBlock &key, const string &plaintext, string &ciphertext)
{
    ECB_Mode<AES>::Encryption encryptor;
    encryptor.SetKey(key, key.size());
    StringSource(plaintext, true, new StreamTransformationFilter(encryptor, new StringSink(ciphertext), BlockPaddingSchemeDef::NO_PADDING));
}

string xorStrings(const string &str1, const string &str2)
{
    if (str1.size() != str2.size())
    {
        throw invalid_argument("Strings must be of equal length for XOR operation.");
    }

    string result;
    result.reserve(str1.size());                                                            // Reserve space to avoid reallocations

    for (size_t i = 0; i < str1.size(); ++i)
    {
        result += static_cast<char>(str1[i] ^ str2[i]);                                     // XOR corresponding characters
    }
    return result;
}

string sha256(const string &input)                                                          // Function to compute SHA-256 hash and return 32 bytes as std::string
{
    SHA256 hash;
    string digest;                                                                          // Leave it uninitialized
    StringSource ss(input, true, new HashFilter(hash, new StringSink(digest)));              // Compute the hash

    return digest;
}

CryptoPP::SecByteBlock generateRandom128BitKey()                                            // Function to generate a random key of length 128 bit
{
    CryptoPP::AutoSeededRandomPool prng;                                                    // Random number generator

    CryptoPP::SecByteBlock key(16);                                                         // 128-bit key (16 bytes)
    prng.GenerateBlock(key, 16);                                                            // Generate random bytes

    return key;                                                                             // Return raw bytes
}

string hashSHAKE(const string &input, size_t outputLength)                                  // Function to compute SHAKE-128 hash of desired length as string
{
    SHAKE128 shake;
    string output;

    shake.Update(reinterpret_cast<const unsigned char*>(input.data()), input.size());
    output.resize(outputLength);
    shake.TruncatedFinal(reinterpret_cast<unsigned char*>(&output[0]), outputLength);

    return output;
}
