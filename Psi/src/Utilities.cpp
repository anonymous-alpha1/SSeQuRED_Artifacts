#include "Psi.h"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% Utitlites: Functions and their Definitions %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

/*
 * K_ep^op = F(K, op||ep), the key under which one epoch's Sigma instance is set up.
 *
 * Separating the epochs by key rather than by a keyword tag does the same job -- two epochs share no
 * address, so successive uploads are unlinkable and one store holds them all -- and it buys the
 * security proof something the tag did not: each epoch is an independent Sigma instance under an
 * independent key, so the reduction is a hybrid over instances rather than an argument about
 * repeated setups under one key. Keywords inside an epoch are therefore just w, as in Pi.
 *
 * The separators keep the encoding injective: the operation is one character and the epoch number
 * contains no bar.
 */
SecByteBlock Psi_EpochKey(const SecByteBlock &K, const bool op, const int ep)
{
    string base((const char *)K.data(), K.size());
    string derived = sha256(base + (op ? "|A|" : "|D|") + to_string(ep));

    return SecByteBlock((const CryptoPP::byte *)derived.data(), 16);                        // AES-128, as MITRA's own key generation produces
}
