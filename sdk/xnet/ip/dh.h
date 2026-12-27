// the 768-bit Diffie-Hellman group of the key exchanges
#ifndef XNET_IP_DH_H
#define XNET_IP_DH_H

// the bytes of each number of the group, a public or private value included.
// the least significant is first, as XcModExp takes them
#define DH_VALUE_SIZE 96

extern "C" const unsigned char xnet_dh_prime[DH_VALUE_SIZE];
extern "C" const unsigned char xnet_dh_generator[DH_VALUE_SIZE];

#endif
